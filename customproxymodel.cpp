#include "customproxymodel.h"
#include <QStringList>

CustomProxyModel::CustomProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
}

bool CustomProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    QModelIndex indexSource = sourceModel()->index(sourceRow, 3, sourceParent); //столбец "Источник ОУ (выш)"
    QModelIndex indexType = sourceModel()->index(sourceRow, 7, sourceParent);   //столбец "Тип модуля"
    QModelIndex indexTarget = sourceModel()->index(sourceRow, 10, sourceParent); //столбец "Цель ОУ (выш)"

    QString sourceValue = indexSource.data().toString();
    QString typeValue = indexType.data().toString();
    QString targetValue = indexTarget.data().toString();

    //получаем текущее регулярное выражение
    QString filterPattern = filterRegularExpression().pattern();

    //разделяем регулярное выражение по ";"
    QStringList filters = filterPattern.split(";");

    //проверяем фильтр для "Источника ОУ (выш)"
    if (filters.size() > 0 && !filters[0].isEmpty()) {
        QRegularExpression sourcePattern(filters[0], QRegularExpression::CaseInsensitiveOption);
        if (!sourceValue.contains(sourcePattern)) {
            return false;
        }
    }

    //проверяем фильтр для "Типа модуля"
    if (filters.size() > 1 && !filters[1].isEmpty()) {
        QRegularExpression typePattern(filters[1], QRegularExpression::CaseInsensitiveOption);
        if (!typeValue.contains(typePattern)) {
            return false;
        }
    }

    //проверяем фильтр для "Цель ОУ (выш)"
    if (filters.size() > 2 && !filters[2].isEmpty()) {
        QRegularExpression targetPattern(filters[2], QRegularExpression::CaseInsensitiveOption);
        if (!targetValue.contains(targetPattern)) {
            return false;
        }
    }

    return true; //строка проходит все фильтры
}
