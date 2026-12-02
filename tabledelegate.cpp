#include "tabledelegate.h"

TableDelegate::TableDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void TableDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    //создаем новую опцию для центрирования текста
    QStyleOptionViewItem opt = option;
    opt.displayAlignment = Qt::AlignCenter; // Выравнивание по центру
    //получаем значение ячейки
    QString value = index.data().toString();
    int column = index.column();
    //определяем цвет фона в зависимости от столбца и значения
    QColor backgroundColor;
    if (column == 7) { //столбец "Тип модуля" (индекс 7)
        if (value == "AO") {
            backgroundColor = QColor(181, 148, 214); //темно-фиолетовый для AO 153, 102, 204
        } else if (value == "AI") {
            backgroundColor = QColor(254, 240, 244); //светло-розовый для AI
        } else if (value == "DO") {
            backgroundColor = QColor(242, 236, 255); //светло-фиолетовый для DO
        } else if (value == "DI") {
            backgroundColor = QColor(252, 222, 247); //розовый для DI
        }
    } else if (column == 8) { //столбец "Адрес" (индекс 8)
        if (index.row() % 2 == 0) {
            backgroundColor = QColor(202, 244, 255); //голубой для четных строк
        }
    } else if (column == 9) { //столбец "Значение" (индекс 9)
        if (index.row() % 2 == 0) {
            backgroundColor = QColor(202, 255, 202); //зеленый для четных строк
        }
    }

    //если цвет не установлен, используем стандартную отрисовку
    if (!backgroundColor.isValid()) {
        QStyledItemDelegate::paint(painter, opt, index);
        return;
    }

    //рисуем фон с заданным цветом
    painter->fillRect(option.rect, backgroundColor);


    //рисуем текст ячейки
    opt.palette.setColor(QPalette::Text, Qt::black); //черный текст
    QStyledItemDelegate::paint(painter, opt, index);
}

QWidget *TableDelegate::createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    if (m_editGuard) {
        int code = m_editGuard(index);
        if (code == 1) {
            // Режим только чтение — без всплывающего окна
            return nullptr;
        } else if (code == 2) {
            // Требуется A5A5 — показываем пояснение
            QMessageBox::information(parent, "Запись недоступна",
                                     "Перед редактированием необходимо отправить 0xA5A5 по адресу 2000 для данного устройства.");
            return nullptr;
        } else if (code == 3) {
            // Устройство недоступно
            QMessageBox::information(parent, "Запись недоступна",
                                     "Устройство недоступно: нет соединения. Запись невозможна.");
            return nullptr;
        } // code == 0 — разрешено
    }
    return QStyledItemDelegate::createEditor(parent, option, index);
}
