#pragma once

#include "iep/core/Database.h"
#include "iep/core/PreviewCache.h"

#include <QAbstractListModel>
#include <QSet>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace iep::app {

class AssetListModel final : public QAbstractListModel {
public:
    explicit AssetListModel(iep::core::Database* database,
                            int pageSize = 500,
                            QObject* parent = nullptr,
                            std::shared_ptr<iep::core::PreviewCache> thumbnailCache = {});
    ~AssetListModel() override;

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] bool canFetchMore(const QModelIndex& parent) const override;
    void fetchMore(const QModelIndex& parent) override;
    void reload();
    void stopThumbnails();
    bool thumbnailsBusy() const { return thumbnailPool_.activeThreadCount() > 0; }

private:
    struct ThumbnailTaskResult {
        QString cacheKey;
        std::int64_t assetId{0};
        bool ok{false};
    };

    [[nodiscard]] QVariant thumbnailData(const iep::core::AssetRecord& asset) const;
    void requestThumbnail(const std::filesystem::path& path,
                          const QString& cacheKey,
                          std::int64_t assetId);

    iep::core::Database* database_{nullptr};
    std::vector<iep::core::AssetRecord> assets_;
    std::int64_t lastId_{0};
    int pageSize_{500};
    bool hasMore_{true};
    bool loading_{false};
    std::shared_ptr<iep::core::PreviewCache> thumbnailCache_;
    mutable QSet<QString> pendingThumbnailKeys_;
    mutable QSet<QString> failedThumbnailKeys_;
    bool stopping_{false};
    std::shared_ptr<std::atomic_bool> thumbnailCancel_{std::make_shared<std::atomic_bool>(false)};
    QThreadPool thumbnailPool_;
};

} // namespace iep::app
