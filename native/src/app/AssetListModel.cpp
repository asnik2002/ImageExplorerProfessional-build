#include "iep/app/AssetListModel.h"

#include <algorithm>
#include <utility>

namespace iep::app {

AssetListModel::AssetListModel(iep::core::Database* database, int pageSize, QObject* parent)
    : QAbstractListModel(parent),
      database_(database),
      pageSize_(std::max(1, pageSize)) {}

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
    if (role == Qt::DisplayRole) return QString::fromStdString(asset.nameUtf8);
    if (role == Qt::UserRole) return QString::fromStdString(asset.pathUtf8);
    if (role == Qt::ToolTipRole) return QString::fromStdString(asset.pathUtf8);
    return {};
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
    endResetModel();
    fetchMore(QModelIndex());
}

} // namespace iep::app
