#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRect>
#include <QTextStream>

#include <cstdio>

#include <algorithm>
#include <array>
#include <utility>
#include <cmath>

namespace {
struct Metrics {
    qint64 pixels{0};
    qint64 exactPixels{0};
    double exactPixelPercent{0.0};
    double meanAbsoluteErrorRgb{0.0};
    double ssimGlobal{1.0};
};

Metrics compareRegion(const QImage& reference, const QImage& candidate, const QRect& requested) {
    const QRect region = requested.intersected(reference.rect()).intersected(candidate.rect());
    Metrics result;
    if (region.isEmpty()) return result;

    std::array<long double, 3> sumReference{};
    std::array<long double, 3> sumCandidate{};
    std::array<long double, 3> sumReferenceSquared{};
    std::array<long double, 3> sumCandidateSquared{};
    std::array<long double, 3> sumCross{};
    long double absoluteError = 0.0L;

    for (int y = region.top(); y <= region.bottom(); ++y) {
        const auto* refLine = reinterpret_cast<const QRgb*>(reference.constScanLine(y));
        const auto* candidateLine = reinterpret_cast<const QRgb*>(candidate.constScanLine(y));
        for (int x = region.left(); x <= region.right(); ++x) {
            const QRgb a = refLine[x];
            const QRgb b = candidateLine[x];
            const std::array<int, 3> av{qRed(a), qGreen(a), qBlue(a)};
            const std::array<int, 3> bv{qRed(b), qGreen(b), qBlue(b)};
            if (av == bv) ++result.exactPixels;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                sumReference[channel] += av[channel];
                sumCandidate[channel] += bv[channel];
                sumReferenceSquared[channel] += static_cast<long double>(av[channel]) * av[channel];
                sumCandidateSquared[channel] += static_cast<long double>(bv[channel]) * bv[channel];
                sumCross[channel] += static_cast<long double>(av[channel]) * bv[channel];
                absoluteError += std::abs(av[channel] - bv[channel]);
            }
            ++result.pixels;
        }
    }

    if (result.pixels == 0) return result;
    result.exactPixelPercent = 100.0 * static_cast<double>(result.exactPixels) /
                               static_cast<double>(result.pixels);
    result.meanAbsoluteErrorRgb = static_cast<double>(
        absoluteError / (static_cast<long double>(result.pixels) * 3.0L));

    constexpr long double c1 = 6.5025L;
    constexpr long double c2 = 58.5225L;
    long double ssimTotal = 0.0L;
    const long double count = static_cast<long double>(result.pixels);
    for (std::size_t channel = 0; channel < 3; ++channel) {
        const long double meanA = sumReference[channel] / count;
        const long double meanB = sumCandidate[channel] / count;
        const long double varianceA = std::max(0.0L, sumReferenceSquared[channel] / count - meanA * meanA);
        const long double varianceB = std::max(0.0L, sumCandidateSquared[channel] / count - meanB * meanB);
        const long double covariance = sumCross[channel] / count - meanA * meanB;
        const long double numerator = (2.0L * meanA * meanB + c1) * (2.0L * covariance + c2);
        const long double denominator = (meanA * meanA + meanB * meanB + c1) *
                                        (varianceA + varianceB + c2);
        ssimTotal += denominator == 0.0L ? 1.0L : numerator / denominator;
    }
    result.ssimGlobal = static_cast<double>(ssimTotal / 3.0L);
    return result;
}

QJsonObject toJson(const Metrics& metrics) {
    QJsonObject object;
    object.insert(QStringLiteral("pixels"), static_cast<double>(metrics.pixels));
    object.insert(QStringLiteral("exactPixels"), static_cast<double>(metrics.exactPixels));
    object.insert(QStringLiteral("exactPixelPercent"), metrics.exactPixelPercent);
    object.insert(QStringLiteral("meanAbsoluteErrorRgb"), metrics.meanAbsoluteErrorRgb);
    object.insert(QStringLiteral("ssimGlobal"), metrics.ssimGlobal);
    return object;
}
} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    const QStringList arguments = app.arguments();
    if (arguments.size() != 4) {
        QTextStream(stderr) << "Usage: iep_ui_compare <reference.png> <candidate.png> <report.json>\n";
        return 2;
    }

    QImage reference(arguments.at(1));
    QImage candidate(arguments.at(2));
    if (reference.isNull() || candidate.isNull()) {
        QTextStream(stderr) << "Unable to load reference or candidate screenshot.\n";
        return 3;
    }
    if (reference.size() != candidate.size()) {
        QTextStream(stderr) << "Screenshot dimensions differ: reference="
                            << reference.width() << "x" << reference.height()
                            << ", candidate=" << candidate.width() << "x" << candidate.height() << "\n";
        return 4;
    }

    reference = reference.convertToFormat(QImage::Format_RGB32);
    candidate = candidate.convertToFormat(QImage::Format_RGB32);
    QImage difference(reference.size(), QImage::Format_RGB32);
    for (int y = 0; y < reference.height(); ++y) {
        const auto* refLine = reinterpret_cast<const QRgb*>(reference.constScanLine(y));
        const auto* candidateLine = reinterpret_cast<const QRgb*>(candidate.constScanLine(y));
        auto* diffLine = reinterpret_cast<QRgb*>(difference.scanLine(y));
        for (int x = 0; x < reference.width(); ++x) {
            const QRgb a = refLine[x];
            const QRgb b = candidateLine[x];
            diffLine[x] = qRgb(
                std::min(255, std::abs(qRed(a) - qRed(b)) * 4),
                std::min(255, std::abs(qGreen(a) - qGreen(b)) * 4),
                std::min(255, std::abs(qBlue(a) - qBlue(b)) * 4));
        }
    }
    const QString diffPath = QFileInfo(arguments.at(3)).absolutePath() +
                             QStringLiteral("/UI_COMPARISON_DIFF.png");
    if (!difference.save(diffPath, "PNG")) {
        QTextStream(stderr) << "Unable to write visual difference image.\n";
        return 6;
    }
    const int width = reference.width();
    const int height = reference.height();

    // Measured 0.4.5 geometry at the common 1280x800 CI viewport:
    // main bottom y=538, thumbnails start y=548, properties x=1144..1279.
    // The right dock spans the full work area and is excluded from thumbnails.
    const int topHeight = std::min(98, height);
    const int statusTop = std::max(topHeight, height - 33);
    const int thumbnailTop = std::max(topHeight, height - 252);
    const int mainBottom = std::max(topHeight, thumbnailTop - 10);
    const int mainHeight = std::max(0, mainBottom - topHeight);
    const int leftWidth = std::min(230, width);
    const int rightWidth = std::min(136, std::max(0, width - leftWidth));
    const int previewWidth = std::max(0, width - leftWidth - rightWidth);
    const std::array<std::pair<QString, QRect>, 6> regions{{
        {QStringLiteral("top_toolbar"), QRect(0, 0, width, topHeight)},
        {QStringLiteral("left_library"), QRect(0, topHeight, leftWidth, mainHeight)},
        {QStringLiteral("preview"), QRect(leftWidth, topHeight, previewWidth, mainHeight)},
        {QStringLiteral("right_properties"), QRect(leftWidth + previewWidth, topHeight, rightWidth, std::max(0, statusTop - topHeight))},
        {QStringLiteral("thumbnails"), QRect(0, thumbnailTop, std::max(0, width - rightWidth), std::max(0, statusTop - thumbnailTop))},
        {QStringLiteral("status"), QRect(0, statusTop, width, std::max(0, height - statusTop))}
    }};

    QJsonObject root;
    root.insert(QStringLiteral("reference"), arguments.at(1));
    root.insert(QStringLiteral("candidate"), arguments.at(2));
    root.insert(QStringLiteral("width"), width);
    root.insert(QStringLiteral("height"), height);
    root.insert(QStringLiteral("method"), QStringLiteral("exact RGB pixels, mean absolute RGB error, global per-channel SSIM"));
    root.insert(QStringLiteral("diffImage"), QStringLiteral("UI_COMPARISON_DIFF.png"));
    root.insert(QStringLiteral("diffAmplification"), 4);
    root.insert(QStringLiteral("global"), toJson(compareRegion(reference, candidate, reference.rect())));
    QJsonArray regionArray;
    for (const auto& entry : regions) {
        QJsonObject region;
        region.insert(QStringLiteral("name"), entry.first);
        region.insert(QStringLiteral("metrics"), toJson(compareRegion(reference, candidate, entry.second)));
        regionArray.append(region);
    }
    root.insert(QStringLiteral("regions"), regionArray);
    QJsonObject referenceGeometry;
    referenceGeometry.insert(QStringLiteral("topHeight"), topHeight);
    referenceGeometry.insert(QStringLiteral("mainBottom"), mainBottom);
    referenceGeometry.insert(QStringLiteral("thumbnailTop"), thumbnailTop);
    referenceGeometry.insert(QStringLiteral("statusTop"), statusTop);
    referenceGeometry.insert(QStringLiteral("libraryWidth"), leftWidth);
    referenceGeometry.insert(QStringLiteral("propertiesWidth"), rightWidth);
    referenceGeometry.insert(QStringLiteral("previewWidth"), previewWidth);
    root.insert(QStringLiteral("referenceGeometry"), referenceGeometry);

    QFile report(arguments.at(3));
    if (!report.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream(stderr) << "Unable to write comparison report: " << report.errorString() << "\n";
        return 5;
    }
    report.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    report.close();

    const QJsonObject global = root.value(QStringLiteral("global")).toObject();
    QTextStream(stdout) << "UI pixel comparison: exact="
                        << global.value(QStringLiteral("exactPixelPercent")).toDouble()
                        << "%, MAE="
                        << global.value(QStringLiteral("meanAbsoluteErrorRgb")).toDouble()
                        << ", global SSIM="
                        << global.value(QStringLiteral("ssimGlobal")).toDouble() << "\n";
    return 0;
}
