#ifndef CUSTOMHEADERSTYLE_H
#define CUSTOMHEADERSTYLE_H

#include <QProxyStyle>
#include <QStyle>
#include <QHeaderView>
#include <QMouseEvent>

class CustomHeaderStyle : public QProxyStyle
{
public:
    explicit CustomHeaderStyle(QStyle *style = nullptr) : QProxyStyle(style) {}

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget = nullptr) const override;
};

class CustomHeaderView : public QHeaderView
{
    Q_OBJECT

public:
    explicit CustomHeaderView(Qt::Orientation orientation, QWidget *parent = nullptr)
        : QHeaderView(orientation, parent) {}

protected:
    void mousePressEvent(QMouseEvent *event) override;
    QSize sectionSizeFromContents(int logicalIndex) const override;

signals:
    void filterButtonClicked(int column);
};

#endif // CUSTOMHEADERSTYLE_H
