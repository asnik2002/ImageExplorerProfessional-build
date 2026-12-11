#pragma once

#include "iep/core/Database.h"

#include <QAbstractListModel>

#include <cstdint>
#include <vector>

namespace iep::app {

class AssetListModel final : public QAbstractListModel {
public:
    explicit AssetListModel(iep::core::Database* database,
                            int pageSize = 500,
                            QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] bool canFetchMore(const QModelIndex& parent) const override;
    void fetchMore(const QModelIndex& parent) override;
    void reload();

private:
    iep::core::Database* database_{nullptr};
    std::vector<iep::core::AssetRecord> assets_;
    std::int64_t lastId_{0};
    int pageSize_{500};
    bool hasMore_{true};
    bool loading_{false};
};

} // namespace iep::app
