#include "iep/app/AssetListModel.h"

#include "iep/core/ImageDecoder.h"

#include <QFutureWatcher>
#include <QIcon>
#include <QPixmap>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace iep::app {
namespace {
std::filesystem::path pathFromUtf8(const std::string& value) {
    const QString text = QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
#ifdef _WIN32
    return std::filesystem::path(text.toStdWString());
#else
    const QByteArray utf8 = text.toUtf8();
    const auto* first = reinterpret_cast<const char8_t*>(utf8.constData());
    return std::filesystem::path(std::u8string(first, first + utf8.size()));
#endif
}
QString qStringFromUtf8(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}
} // namespace

AssetListModel::AssetListModel(
    iep::core::Database* database,
    int pageSize,
    QObject* parent,
    std::shared_ptr<iep::core::PreviewCache> thumbnailCache
)
    : QAbstractListModel(parent),
      database_(database),
      pageSize_(std::max(1, pageSize)),
      thumbnailCache_(thumbnailCache ? std::move(thumbnailCache)
                                     : std::make_shared<iep::core::PreviewCache>()) {
    thumbnailPool_.setMaxThreadCount(2);
    thumbnailPool_.setExpiryTimeout(30000);
}

AssetListModel::~AssetListModel() {
    stopThumbnails();
    thumbnailPool_.waitForDone();
}

void AssetListModel::stopThumbnails() {
    stopping_ = true;
    thumbnailCancel_->store(true, std::memory_order_relaxed);
    // Let queued tasks finish with a cancellation result; clearing the pool
    // may strand futures before their finished handlers run.
}

int AssetListModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(assets_.size());
}

QVariant AssetListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 ||
        static_cast<std::size_t>(index.row()) >= assets_.size()) {
        return {};
    }
    const auto& asset = assets_[static_cast<std::size_t>(index.row())];
    if (role == Qt::DisplayRole) return qStringFromUtf8(asset.nameUtf8);
    if (role == Qt::UserRole) return qStringFromUtf8(asset.pathUtf8);
    if (role == Qt::UserRole + 1) return QVariant::fromValue<qlonglong>(asset.id);
    if (role == Qt::UserRole + 2) return QVariant::fromValue<qlonglong>(asset.mtimeNs);
    if (role == Qt::ToolTipRole) return qStringFromUtf8(asset.pathUtf8);
    if (role == Qt::DecorationRole) return thumbnailData(asset);
    return {};
}

QVariant AssetListModel::thumbnailData(const iep::core::AssetRecord& asset) const {
    if (stopping_ || !thumbnailCache_) return {};
    const auto path = pathFromUtf8(asset.pathUtf8);
    const std::string fileKey = iep::core::ImageDecoder::cacheKey(path);
    if (fileKey.empty()) return {};
    // MainWindow shares this LRU with the large preview. Resolution is part
    // of the cached representation, independently of the file fingerprint.
    const std::string key = "thumb:160x120:" + fileKey;

    const auto cached = thumbnailCache_->get(key);
    if (cached.has_value()) return QVariant::fromValue(QIcon(QPixmap::fromImage(*cached)));

    const QString cacheKey = QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size()));
    if (!pendingThumbnailKeys_.contains(cacheKey) &&
        !failedThumbnailKeys_.contains(cacheKey) &&
        pendingThumbnailKeys_.size() < 64) {
        auto* self = const_cast<AssetListModel*>(this);
        self->requestThumbnail(path, cacheKey, asset.id);
    }
    return {};
}

void AssetListModel::requestThumbnail(const std::filesystem::path& path,
                                      const QString& cacheKey,
                                      std::int64_t assetId) {
    if (pendingThumbnailKeys_.contains(cacheKey) || !thumbnailCache_) return;
    pendingThumbnailKeys_.insert(cacheKey);

    auto* watcher = new QFutureWatcher<ThumbnailTaskResult>(this);
    connect(watcher, &QFutureWatcher<ThumbnailTaskResult>::finished, this, [this, watcher]() {
        const ThumbnailTaskResult result = watcher->result();
        pendingThumbnailKeys_.remove(result.cacheKey);
        if (!result.ok) {
            failedThumbnailKeys_.insert(result.cacheKey);
        } else {
            // Keyset pages are ordered by ID. A reset may have removed this
            // asset while the worker was running.
            const auto hit = std::lower_bound(assets_.begin(), assets_.end(), result.assetId,
                [](const iep::core::AssetRecord& asset, std::int64_t id) { return asset.id < id; });
            if (hit != assets_.end() && hit->id == result.assetId) {
                const QModelIndex item = index(static_cast<int>(hit - assets_.begin()), 0);
                emit dataChanged(item, item, {Qt::DecorationRole});
            }
        }
        watcher->deleteLater();
    });

    const auto cache = thumbnailCache_;
    const auto cancel = thumbnailCancel_;
    watcher->setFuture(QtConcurrent::run(&thumbnailPool_, [path, cacheKey, assetId, cache, cancel]() {
        ThumbnailTaskResult result;
        result.cacheKey = cacheKey;
        result.assetId = assetId;
        if (cancel->load(std::memory_order_relaxed)) return result;
        const auto key = iep::core::ImageDecoder::cacheKey(path);
        if (key.empty() || "thumb:160x120:" + key != cacheKey.toStdString()) return result;
        const auto decoded = iep::core::ImageDecoder::decodeIsolatedPreview(path, QSize(160, 120), 0, cancel.get());
        result.ok = decoded.ok() && !cancel->load(std::memory_order_relaxed) &&
            key == iep::core::ImageDecoder::cacheKey(path);
        if (result.ok) cache->put(cacheKey.toStdString(), decoded.image);
        return result;
    }));
}

bool AssetListModel::canFetchMore(const QModelIndex& parent) const {
    return !parent.isValid() && hasMore_ && !loading_ && database_ != nullptr;
}

void AssetListModel::fetchMore(const QModelIndex& parent) {
    if (parent.isValid() || loading_ || !hasMore_ || database_ == nullptr) return;
    loading_ = true;
    const auto page = database_->listAssetsAfterId(lastId_, pageSize_);
    if (page.empty()) {
        hasMore_ = false;
        loading_ = false;
        return;
    }

    const int first = static_cast<int>(assets_.size());
    const int last = first + static_cast<int>(page.size()) - 1;
    beginInsertRows(QModelIndex(), first, last);
    for (const auto& asset : page) assets_.push_back(asset);
    lastId_ = assets_.back().id;
    endInsertRows();

    if (static_cast<int>(page.size()) < pageSize_) hasMore_ = false;
    loading_ = false;
}

void AssetListModel::reload() {
    beginResetModel();
    assets_.clear();
    lastId_ = 0;
    hasMore_ = true;
    loading_ = false;
    failedThumbnailKeys_.clear();
    endResetModel();
    fetchMore(QModelIndex());
}

} // namespace iep::app
