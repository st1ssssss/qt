#include "customheaderstyle.h"
#include <QPainter>
#include <QHeaderView>
#include <QComboBox>
#include <QVBoxLayout>
#include <QFontMetrics>

void CustomHeaderStyle::drawControl(QStyle::ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const
{
    if (element == CE_HeaderLabel && widget) {
        const QStyleOptionHeader *headerOption = qstyleoption_cast<const QStyleOptionHeader *>(option);
        if (headerOption && (headerOption->section == 3 || headerOption->section == 7 || headerOption->section == 10)) {
            QString filterText;
            if (headerOption->section == 3) {
                filterText = "⚙️"; // Источник ОУ (выш)
            } else if (headerOption->section == 7) {
                filterText = "🔍"; // Тип модуля
            } else {
                filterText = "🚩"; // Цель ОУ (выш)
            }
            const int rightPadding = 6;
            const int leftPadding = 6;

            QFontMetrics fm(painter->font());
            const int iconW = fm.horizontalAdvance(filterText);
            const int iconH = fm.height() + 2;


            // Прямоугольник для текста и иконки
            QRect rect = option->rect;
            QRect iconRect(rect.right() - iconW - rightPadding,
                           rect.y() + (rect.height() - iconH) / 2,
                           iconW, iconH);
            QRect textRect = rect.adjusted(leftPadding, 0, -(iconW + rightPadding + 4), 0);

            // Рисуем текст (с обрезкой) и иконку
            painter->save();
            QString elided = fm.elidedText(headerOption->text, Qt::ElideRight, textRect.width());
            painter->setPen(headerOption->palette.color(QPalette::ButtonText));
            painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignHCenter, elided);
            painter->setPen(Qt::black);
            painter->drawText(iconRect, Qt::AlignVCenter | Qt::AlignLeft, filterText);
            painter->restore();
            return;
        }
    }
    QProxyStyle::drawControl(element, option, painter, widget);
}

void CustomHeaderView::mousePressEvent(QMouseEvent *event)
{
    int logicalIndex = logicalIndexAt(event->pos());

    // Реагируем только на клики по иконке справа
    if (logicalIndex == 3 || logicalIndex == 7 || logicalIndex == 10) {
        QString filterText = (logicalIndex == 3) ? QStringLiteral("⚙️")
                                                 : (logicalIndex == 7) ? QStringLiteral("🔍")
                                                                       : QStringLiteral("🚩");
        const int rightPadding = 6;

        int sectionX = sectionViewportPosition(logicalIndex);
        int sectionW = sectionSize(logicalIndex);
        QRect sectionRect(sectionX, 0, sectionW, height());

        QFontMetrics fm(font());
        int iconW = fm.horizontalAdvance(filterText);
        int iconH = fm.height();
        QRect iconRect(sectionRect.right() - iconW - rightPadding,
                       sectionRect.y() + (sectionRect.height() - iconH) / 2,
                       iconW, iconH);

        if (iconRect.contains(event->pos())) {
            emit filterButtonClicked(logicalIndex);
            event->accept();
            return;

        }
    }
    QHeaderView::mousePressEvent(event);
}


QSize CustomHeaderView::sectionSizeFromContents(int logicalIndex) const
{
    QSize sz = QHeaderView::sectionSizeFromContents(logicalIndex);
    if (logicalIndex == 3 || logicalIndex == 7 || logicalIndex == 10) {
        // Резерв под иконку и отступы, чтобы не происходило налезание
        sz.setWidth(sz.width() + 18);
    }
    return sz;
}
