#ifndef TABLEDELEGATE_H
#define TABLEDELEGATE_H

#include <QStyledItemDelegate>
#include <QPainter>
#include <functional>
#include <QMessageBox>

class TableDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit TableDelegate(QObject *parent = nullptr);

    //переопределяем метод для рисования ячеек
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // guard должен возвращать код:
    // 0 - разрешить редактирование
    // 1 - запрещено из-за режима "Только чтение"
    // 2 - запрещено: требуется A5A5
    void setEditGuard(std::function<int(const QModelIndex&)> guard) { m_editGuard = std::move(guard); }

private:
    std::function<int(const QModelIndex&)> m_editGuard;
};

#endif // TABLEDELEGATE_H
