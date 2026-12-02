#include "colordelegate.h"
#include <QPainter>
#include <QBrush>

ColorDelegate::ColorDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void ColorDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    // Получаем значение ячейки
    QString value = index.data().toString();
    int column = index.column();

    // Определяем цвет фона в зависимости от столбца и значения
    QColor backgroundColor;

    if (column == 7) { // Столбец "Тип модуля" (индекс 7)
        if (value == "AO") {
            backgroundColor = QColor(153, 102, 204); // Фиолетовый для AO
        } else if (value == "AI") {
            backgroundColor = QColor(254, 240, 244); // Темно-фиолетовый для AI
        } else if (value == "DO") {
            backgroundColor = QColor(255, 236, 253); // Светло-фиолетовый для DO
        } else if (value == "DI") {
            backgroundColor = QColor(242, 236, 255); // Бирюзово-фиолетовый для DI
        }
    } else if (column == 8) { // Столбец "Адрес" (индекс 8)
        if (index.row() % 2 == 0) {
            backgroundColor = QColor(202, 244, 255); // Голубой для чётных строк
        }
    } else if (column == 9) { // Столбец "Значение" (индекс 9)
        if (index.row() % 2 == 0) {
            backgroundColor = QColor(202, 255, 202); // Зелёный для чётных строк
        }
    }

    // Если цвет не установлен, используем стандартный фон
    if (!backgroundColor.isValid()) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }

    // Рисуем фон с заданным цветом
    painter->fillRect(option.rect, backgroundColor);

    // Рисуем текст ячейки
    QStyleOptionViewItem opt = option;
    opt.palette.setColor(QPalette::Text, Qt::black); // Чёрный текст
    QStyledItemDelegate::paint(painter, opt, index);
}
