#ifndef EXCELMODEL_H
#define EXCELMODEL_H

#include <QAbstractTableModel>
#include <xlsxdocument.h>
#include <QStringList>

class ExcelModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    explicit ExcelModel(QObject *parent = nullptr);

    //методы модели
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    //загрузка данных из Excel
    bool loadFromExcel(const QString &filePath, const QString &sheetName);
    //загрузка данных из Excel, но по конкретным столбцам:
//    "Кабель" - соответствует столбцу A
//    "Жила" - соответствует столбцу B
//    "Источник ОУ (выш)" - соответствует столбцу С
//    "IP-адрес" - соответствует столбцу D
//    "Тип модуля" - соответствует столбцу H
//    "Цель ОУ (выш)" - соответствует столбцу M
//    "Адрес" - соответствует столбцу K
//    "Значение" - соответствует столбцу U
//    "Цель опис. вывода" - соответствует столбцу O
    bool loadResultsData(const QString &filePath, const QString &sheetName);
    bool loadSpecFromExcel(const QString &filePath, const QString &sheetName);
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    //метод для установки флага редактируемости
    Qt::ItemFlags flags(const QModelIndex &index) const override;

signals:
    void valueChanged(int row, quint16 newValue);

private:
    QStringList headers; //заголовки столбцов
    QList<QList<QString>> dataRows; //данные таблицы
    QList<QList<QString>> dataRowsResult; //данные таблицы "Результат"
};

#endif // EXCELMODEL_H
