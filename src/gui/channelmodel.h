#pragma once
#include "f4hwn.h"
#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>
#include <QTableView>

// The memory channels of the working image, one row per slot. Which scan list columns
// mean something depends on the image's firmware: List1-List3 on v4.3, ScanList on Fusion.
class ChannelModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Num, Name, Freq, Shift, Offset, RxTone, TxTone, Mode, Width, Power, Step, List1, List2, List3, ScanList,
                  Compander, Scrambler, BusyLock, TxLock, Reverse, PttId, ColumnCount };
    enum { OptionsRole = Qt::UserRole + 1, EmptyRole };

    explicit ChannelModel(QObject *parent = nullptr);
    // Both images stay owned by the caller; call reload() after replacing their contents.
    void setImages(QByteArray *work, const QByteArray *base);
    void reload();

    int rowCount(const QModelIndex & = {}) const override;
    int columnCount(const QModelIndex & = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;

    k5::Channel channel(int row) const;
    void setChannel(int row, const k5::Channel &channel);
    void swapChannels(int a, int b);
    int bandMarkerProblemCount() const;
    int fixBandMarkers();
    int problemCount() const;
    QString lastError() const { return m_error; }

signals:
    void edited();
    void rejected(const QString &reason);
    // A cell was given a new value through setData(), as when the user edits it.
    void cellSet(int row, int column, const QVariant &value, int role);

private:
    bool ready() const { return m_work && k5::modelOf(*m_work) != k5::Model::None; }
    QStringList options(int column) const;
    QString text(const k5::Channel &channel, int column) const;
    bool fail(const QString &reason);
    QByteArray *m_work = nullptr;
    const QByteArray *m_base = nullptr;
    QString m_error;
};

class ChannelFilter : public QSortFilterProxyModel {
    Q_OBJECT
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setText(const QString &text) { m_text = text.trimmed(); invalidateFilter(); }
    void setHideEmpty(bool hide) { m_hideEmpty = hide; invalidateFilter(); }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    QString m_text;
    bool m_hideEmpty = false;
};

// The channel table. Clicking a cell of a row that is already part of a selection of
// several rows keeps that selection, so the cell can be edited for all of them. Clicking
// the "#" column, or any row outside the selection, selects as usual.
class ChannelTable : public QTableView {
public:
    using QTableView::QTableView;

protected:
    QItemSelectionModel::SelectionFlags selectionCommand(const QModelIndex &index, const QEvent *event = nullptr) const override;
};

// Offers a drop-down for columns that have a fixed set of values.
class ChannelDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override;
};
