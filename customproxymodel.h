#ifndef CUSTOMPROXYMODEL_H
#define CUSTOMPROXYMODEL_H

#include <QSortFilterProxyModel>

class CustomProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit CustomProxyModel(QObject *parent = nullptr);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QStringList selectedSources;             // Столбец 3: Источник ОУ (выш)
    QStringList selectedTypes;               // Столбец 7: Тип модуля
    QStringList selectedTargetSources;       // Столбец 10: Цель ОУ (выш)
    QStringList selectedOutputDescriptions;  // Столбец 11: Цель опис. Вывода
};

#endif // CUSTOMPROXYMODEL_H
