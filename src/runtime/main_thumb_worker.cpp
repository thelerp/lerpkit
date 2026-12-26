// Out-of-process sandboxed thumbnail decoder for LerpKit.
// Decodes untrusted images, videos (FFmpeg), and PDFs (Poppler) in an isolated worker
// with RLIMIT_AS, RLIMIT_CPU, PR_SET_NO_NEW_PRIVS, and Linux Landlock (read-only single
// input file, write-only thumbnail cache, zero TCP network, zero cross-domain signals)
// so corrupt media or decoder exploits can never crash or compromise apps or user files.
//
// Usage: lerp-thumb-worker <source-path> <max-width> <max-height>
// Output on stdout: raw PNG bytes (or non-zero exit on error).
#include "Sandbox.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>
#include <QUrl>

#ifdef LERP_THUMB_HAS_FFMPEG
#include <cmath>
#if defined(__GLIBCXX__) && !defined(_GLIBCXX_MATH_H)
#define _GLIBCXX_MATH_H 1
#endif
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/log.h>
#include <libswscale/swscale.h>
}
#endif

#ifdef LERP_THUMB_HAS_POPPLER
#include <poppler-qt6.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {

void applySandboxLimits() {
  ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);

  // Cap virtual memory at 1536 MiB and CPU time at 8 s to neutralize media bombs
  // while accommodating 8K wallpapers, 4K HEVC/AV1 keyframes, and complex PDF pages.
  constexpr rlim_t kMemLimit = 1536ULL * 1024ULL * 1024ULL;
  const rlimit asLimit{kMemLimit, kMemLimit};
  ::setrlimit(RLIMIT_AS, &asLimit);

  const rlimit cpuLimit{8, 8};
  ::setrlimit(RLIMIT_CPU, &cpuLimit);

  // Never dump cores from untrusted media decoders.
  const rlimit coreLimit{0, 0};
  ::setrlimit(RLIMIT_CORE, &coreLimit);
}

bool isVideoSuffix(const QString& ext) {
  static const QStringList kVideo = {
      QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"),
      QStringLiteral("avi"), QStringLiteral("mov"), QStringLiteral("flv"),
      QStringLiteral("wmv"), QStringLiteral("m4v"), QStringLiteral("ogv"),
      QStringLiteral("ts"),  QStringLiteral("m2ts"), QStringLiteral("3gp"),
      QStringLiteral("mpg"), QStringLiteral("mpeg"),
  };
  return kVideo.contains(ext);
}

bool isPdfSuffix(const QString& ext) {
  return ext == QLatin1String("pdf");
}

#if defined(LERP_THUMB_HAS_FFMPEG) || defined(LERP_THUMB_HAS_POPPLER)
QImage roundClipImage(const QImage& src, qreal radius, bool fillWhiteBg = false) {
  if (src.isNull()) return {};
  QImage out(src.size(), QImage::Format_ARGB32_Premultiplied);
  out.fill(Qt::transparent);
  QPainter p(&out);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  QPainterPath path;
  path.addRoundedRect(QRectF(0.0, 0.0, src.width(), src.height()), radius, radius);
  p.setClipPath(path);
  if (fillWhiteBg) {
    p.fillRect(out.rect(), Qt::white);
  }
  p.drawImage(0, 0, src);
  return out;
}
#endif

#ifdef LERP_THUMB_HAS_FFMPEG
QImage decorateVideoThumbnail(const QImage& frame) {
  if (frame.isNull()) return {};
  const qreal minSide = std::min(frame.width(), frame.height());
  const qreal cornerR = std::clamp(minSide * 0.075, 4.0, 14.0);
  QImage out = roundClipImage(frame, cornerR, false);

  // Subtle translucent dark circular play indicator in the bottom-right corner
  // so videos are unmistakably distinguishable from still photos at any zoom level.
  QPainter p(&out);
  p.setRenderHint(QPainter::Antialiasing, true);
  const qreal badgeD = std::clamp(minSide * 0.28, 18.0, 52.0);
  const qreal margin = std::clamp(minSide * 0.06, 4.0, 12.0);
  const QRectF badgeRect(out.width() - badgeD - margin,
                         out.height() - badgeD - margin,
                         badgeD, badgeD);

  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 168));
  p.drawEllipse(badgeRect);

  const QPointF c = badgeRect.center();
  const qreal r = badgeD * 0.24;
  QPolygonF tri;
  tri << QPointF(c.x() - r * 0.62, c.y() - r * 0.92)
      << QPointF(c.x() + r * 1.12, c.y())
      << QPointF(c.x() - r * 0.62, c.y() + r * 0.92);
  p.setBrush(QColor(255, 255, 255, 238));
  p.drawPolygon(tri);
  return out;
}
#endif

QImage loadImageScaled(const QString& path, const QSize& target) {
  QImageReader::setAllocationLimit(384); // MiB (supports up to 8K uncompressed RGBA wallpapers)
  QImageReader reader(path);
  reader.setAutoTransform(true);

  const QSize sz = reader.size();
  if (sz.isValid() && target.isValid() && (sz.width() > target.width() || sz.height() > target.height())) {
    reader.setScaledSize(sz.scaled(target, Qt::KeepAspectRatio));
  }

  QImage img = reader.read();
  if (img.isNull()) return {};
  if (target.isValid() && (img.width() > target.width() || img.height() > target.height())) {
    img = img.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }
  return img;
}

#ifdef LERP_THUMB_HAS_FFMPEG
double frameBrightnessScore(const QImage& img) {
  if (img.isNull() || img.width() < 4 || img.height() < 4) return 0.0;
  const int stepX = std::max(1, img.width() / 16);
  const int stepY = std::max(1, img.height() / 16);
  double sum = 0.0;
  double sumSq = 0.0;
  int count = 0;
  for (int y = 0; y < img.height(); y += stepY) {
    const uchar* row = img.constScanLine(y);
    for (int x = 0; x < img.width(); x += stepX) {
      const uchar* px = row + x * 4;
      const double lum = 0.299 * px[0] + 0.587 * px[1] + 0.114 * px[2];
      sum += lum;
      sumSq += lum * lum;
      ++count;
    }
  }
  if (count == 0) return 0.0;
  const double mean = sum / count;
  const double var = std::max(0.0, (sumSq / count) - mean * mean);
  // Prefer frames that are neither pure black nor completely flat uniform color.
  return mean * 0.4 + std::sqrt(var) * 1.4;
}

QImage convertFrameToQImage(const AVFrame* frame, const AVStream* stream, const QSize& target) {
  if (!frame || frame->width <= 0 || frame->height <= 0) return {};

  // Compute display dimensions accounting for non-square sample aspect ratio (SAR).
  double dispW = frame->width;
  double dispH = frame->height;
  AVRational sar = frame->sample_aspect_ratio;
  if (sar.num <= 0 || sar.den <= 0) sar = stream->sample_aspect_ratio;
  if (sar.num > 0 && sar.den > 0 && sar.num != sar.den) {
    dispW = frame->width * (static_cast<double>(sar.num) / static_cast<double>(sar.den));
  }

  // Check rotation metadata (phone portrait videos).
  int rotDeg = 0;
  if (stream->codecpar && stream->codecpar->coded_side_data && stream->codecpar->nb_coded_side_data > 0) {
    if (const AVPacketSideData* sd = av_packet_side_data_get(
            stream->codecpar->coded_side_data,
            stream->codecpar->nb_coded_side_data,
            AV_PKT_DATA_DISPLAYMATRIX);
        sd && sd->size >= static_cast<std::size_t>(9 * sizeof(int32_t))) {
      const double rot = -av_display_rotation_get(reinterpret_cast<const int32_t*>(sd->data));
      if (std::isfinite(rot)) {
        rotDeg = static_cast<int>(std::lround(rot / 90.0)) * 90;
        rotDeg = ((rotDeg % 360) + 360) % 360;
      }
    }
  }

  const bool swapAxes = (rotDeg == 90 || rotDeg == 270);
  const QSize fitBound = swapAxes ? QSize(target.height(), target.width()) : target;
  const double scale = std::min(1.0, std::min(fitBound.width() / dispW, fitBound.height() / dispH));
  const int dstW = std::max(1, static_cast<int>(std::lround(dispW * scale)));
  const int dstH = std::max(1, static_cast<int>(std::lround(dispH * scale)));

  SwsContext* sws = sws_getContext(
      frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
      dstW, dstH, AV_PIX_FMT_RGBA,
      SWS_BILINEAR, nullptr, nullptr, nullptr);
  if (!sws) return {};

  QImage img(dstW, dstH, QImage::Format_RGBA8888);
  uint8_t* dstData[4] = {img.bits(), nullptr, nullptr, nullptr};
  int dstLinesize[4] = {static_cast<int>(img.bytesPerLine()), 0, 0, 0};
  sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dstData, dstLinesize);
  sws_freeContext(sws);

  if (rotDeg != 0) {
    QTransform tr;
    tr.rotate(rotDeg);
    img = img.transformed(tr, Qt::SmoothTransformation);
  }
  return img;
}

QImage loadVideoScaled(const QString& path, const QSize& target) {
  av_log_set_level(AV_LOG_QUIET);

  AVFormatContext* fmt = nullptr;
  const QByteArray localPath = QFile::encodeName(path);
  if (avformat_open_input(&fmt, localPath.constData(), nullptr, nullptr) < 0 || !fmt) {
    return {};
  }

  QImage result;
  AVCodecContext* codecCtx = nullptr;
  AVPacket* pkt = nullptr;
  AVFrame* frame = nullptr;

  auto cleanup = [&]() {
    if (frame) av_frame_free(&frame);
    if (pkt) av_packet_free(&pkt);
    if (codecCtx) avcodec_free_context(&codecCtx);
    if (fmt) avformat_close_input(&fmt);
  };

  if (avformat_find_stream_info(fmt, nullptr) < 0) {
    cleanup();
    return {};
  }

  // Prefer the real video stream (skip embedded cover art unless nothing else exists).
  int videoIdx = -1;
  int attachedPicIdx = -1;
  for (unsigned i = 0; i < fmt->nb_streams; ++i) {
    AVStream* st = fmt->streams[i];
    if (!st || !st->codecpar || st->codecpar->codec_type != AVMEDIA_TYPE_VIDEO) continue;
    if (st->disposition & AV_DISPOSITION_ATTACHED_PIC) {
      if (attachedPicIdx < 0) attachedPicIdx = static_cast<int>(i);
    } else if (videoIdx < 0) {
      videoIdx = static_cast<int>(i);
    }
  }
  if (videoIdx < 0) videoIdx = attachedPicIdx;
  if (videoIdx < 0) {
    cleanup();
    return {};
  }

  AVStream* stream = fmt->streams[videoIdx];
  const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
  if (!codec) {
    cleanup();
    return {};
  }

  codecCtx = avcodec_alloc_context3(codec);
  if (!codecCtx || avcodec_parameters_to_context(codecCtx, stream->codecpar) < 0) {
    cleanup();
    return {};
  }

  // Keep memory tiny inside Landlock RLIMIT_AS and decode keyframes immediately.
  codecCtx->thread_count = 1;
  if (avcodec_open2(codecCtx, codec, nullptr) < 0) {
    cleanup();
    return {};
  }

  pkt = av_packet_alloc();
  frame = av_frame_alloc();
  if (!pkt || !frame) {
    cleanup();
    return {};
  }

  auto decodeFirstGoodFrame = [&](int maxPackets, int maxDecodedFrames) -> QImage {
    QImage bestImg;
    double bestScore = -1.0;
    int packetsRead = 0;
    int framesDecoded = 0;

    while (packetsRead < maxPackets && framesDecoded < maxDecodedFrames && av_read_frame(fmt, pkt) >= 0) {
      if (pkt->stream_index == videoIdx) {
        ++packetsRead;
        if (avcodec_send_packet(codecCtx, pkt) >= 0) {
          while (avcodec_receive_frame(codecCtx, frame) >= 0) {
            ++framesDecoded;
            QImage candidate = convertFrameToQImage(frame, stream, target);
            const double score = frameBrightnessScore(candidate);
            if (score > bestScore) {
              bestScore = score;
              bestImg = std::move(candidate);
            }
            av_frame_unref(frame);
            // Stop as soon as we get a clearly visible non-black frame.
            if (bestScore >= 24.0) {
              av_packet_unref(pkt);
              return bestImg;
            }
            if (framesDecoded >= maxDecodedFrames) break;
          }
        }
      }
      av_packet_unref(pkt);
    }

    // Flush decoder for single-frame / very short clips.
    if (bestImg.isNull()) {
      avcodec_send_packet(codecCtx, nullptr);
      if (avcodec_receive_frame(codecCtx, frame) >= 0) {
        bestImg = convertFrameToQImage(frame, stream, target);
        av_frame_unref(frame);
      }
    }
    return bestImg;
  };

  // Seek ~15% into the video (capped at 8 s) to avoid black fade-in intros.
  bool sought = false;
  if (fmt->duration != AV_NOPTS_VALUE && fmt->duration > 2 * AV_TIME_BASE) {
    const int64_t seekUs = std::min<int64_t>(fmt->duration * 15 / 100, 8LL * AV_TIME_BASE);
    if (av_seek_frame(fmt, -1, seekUs, AVSEEK_FLAG_BACKWARD) >= 0) {
      avcodec_flush_buffers(codecCtx);
      sought = true;
    }
  }

  result = decodeFirstGoodFrame(96, 8);
  if (result.isNull() && sought) {
    // Fallback to stream start if seeking overshot or container index was sparse.
    if (av_seek_frame(fmt, -1, 0, AVSEEK_FLAG_BACKWARD) >= 0) {
      avcodec_flush_buffers(codecCtx);
      result = decodeFirstGoodFrame(96, 6);
    }
  }

  cleanup();
  return decorateVideoThumbnail(result);
}
#endif // LERP_THUMB_HAS_FFMPEG

#ifdef LERP_THUMB_HAS_POPPLER
QImage loadPdfScaled(const QString& path, const QSize& target) {
  std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(path);
  if (!doc || doc->isLocked() || doc->numPages() <= 0) return {};

  doc->setRenderHint(Poppler::Document::Antialiasing, true);
  doc->setRenderHint(Poppler::Document::TextAntialiasing, true);
  doc->setPaperColor(Qt::white);

  std::unique_ptr<Poppler::Page> page = doc->page(0);
  if (!page) return {};

  const QSizeF ptSize = page->pageSizeF();
  if (ptSize.width() <= 0.0 || ptSize.height() <= 0.0) return {};

  const double dpiX = 72.0 * (static_cast<double>(target.width()) / ptSize.width());
  const double dpiY = 72.0 * (static_cast<double>(target.height()) / ptSize.height());
  const double dpi = std::clamp(std::min(dpiX, dpiY), 12.0, 220.0);

  QImage img = page->renderToImage(dpi, dpi);
  if (img.isNull()) return {};
  if (img.width() > target.width() || img.height() > target.height()) {
    img = img.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  }

  const qreal cornerR = std::clamp(std::min(img.width(), img.height()) * 0.04, 3.0, 8.0);
  return roundClipImage(img, cornerR, true);
}
#endif // LERP_THUMB_HAS_POPPLER

} // namespace

int main(int argc, char* argv[]) {
  applySandboxLimits();
  QCoreApplication app(argc, argv);

  if (argc < 4) return 2;
  const QString sourcePath = QString::fromLocal8Bit(argv[1]);
  const int maxW = std::clamp(std::atoi(argv[2]), 16, 1024);
  const int maxH = std::clamp(std::atoi(argv[3]), 16, 1024);
  const QSize target(maxW, maxH);

  const QFileInfo info(sourcePath);
  if (!info.exists() || !info.isFile()) return 1;

  const QString canonical = info.canonicalFilePath();
  const QString thumbCacheDir = QDir::homePath() + QStringLiteral("/.cache/thumbnails");
  QDir().mkpath(thumbCacheDir + QStringLiteral("/normal"));

  // Lock down the process with Landlock BEFORE touching untrusted image/video/PDF codecs.
  lerp::kit::runtime::applyThumbWorkerSandbox(
      sourcePath.toStdString(), canonical.toStdString(), thumbCacheDir.toStdString());

  const QString ext = info.suffix().toLower();
  const bool isVideo = isVideoSuffix(ext);
  const bool isPdf = isPdfSuffix(ext);

  QImage img;
  if (isVideo) {
#ifdef LERP_THUMB_HAS_FFMPEG
    img = loadVideoScaled(sourcePath, target);
#endif
  } else if (isPdf) {
#ifdef LERP_THUMB_HAS_POPPLER
    img = loadPdfScaled(sourcePath, target);
#endif
  } else {
    img = loadImageScaled(sourcePath, target);
  }
  if (img.isNull()) return 1;

  QByteArray pngBytes;
  QBuffer buf(&pngBytes);
  buf.open(QIODevice::WriteOnly);
  if (!img.save(&buf, "PNG")) return 1;

  // Always cache video & PDF thumbnails (expensive to decode even for small files),
  // plus larger images (>= 256 KiB), so subsequent folder opens are instant (<1ms).
  if (!canonical.isEmpty() && (isVideo || isPdf || info.size() >= 256 * 1024)) {
    const QByteArray uri = QUrl::fromLocalFile(canonical).toEncoded();
    const QString md5 = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex());
    const QString dirPath = thumbCacheDir + QStringLiteral("/normal");
    const QString outPath = dirPath + QLatin1Char('/') + md5 + QStringLiteral(".png");
    const QString tmpPath = outPath + QStringLiteral(".tmp.%1").arg(::getpid());
    QFile f(tmpPath);
    if (f.open(QIODevice::WriteOnly)) {
      f.write(pngBytes);
      f.close();
      QFile::remove(outPath);
      QFile::rename(tmpPath, outPath);
    }
  }

  std::fwrite(pngBytes.constData(), 1, static_cast<std::size_t>(pngBytes.size()), stdout);
  std::fflush(stdout);
  return 0;
}
