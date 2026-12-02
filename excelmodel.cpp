#include "excelmodel.h"
#include <QtDebug>
#include <QMessageBox>

ExcelModel::ExcelModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}


int ExcelModel::rowCount(const QModelIndex & /*parent*/) const
{
    return dataRows.size();
}

int ExcelModel::columnCount(const QModelIndex & /*parent*/) const
{
    return headers.size();
}

QVariant ExcelModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || role != Qt::DisplayRole)
        return QVariant();

    int row = index.row();
    int col = index.column();

    if (row >= 0 && row < dataRows.size() && col >= 0 && col < dataRows[row].size())
        return dataRows[row][col];

    return QVariant();
}

QVariant ExcelModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return QVariant();

    if (orientation == Qt::Horizontal && section < headers.size())
        return headers[section];

    return QVariant();
}

bool ExcelModel::loadFromExcel(const QString &filePath, const QString &sheetName)
{
    QXlsx::Document xlsx(filePath);
    if (!xlsx.load()) {
        qWarning() << "Не удалось загрузить файл Excel.";
        return false;
    }

    xlsx.selectSheet(sheetName);

    int rows = xlsx.dimension().lastRow();
    int cols = xlsx.dimension().lastColumn();

    //загружаем заголовки
    for (int col = 1; col <= cols; ++col) {
        headers.append(xlsx.read(1, col).toString());
    }

    //загружаем данные
    dataRows.clear();
    for (int row = 2; row <= rows; ++row) { //начинаем с 2 строки (пропускаем заголовки)
        QList<QString> rowData;
        for (int col = 1; col <= cols; ++col) {
            rowData.append(xlsx.read(row, col).toString());
        }
        dataRows.append(rowData);
    }

    emit layoutChanged(); //уведомляем о изменении данных
    return true;
}

bool ExcelModel::loadSpecFromExcel(const QString &filePath, const QString &sheetName)
{
    QXlsx::Document xlsx(filePath);
    if (!xlsx.load()) {
        qWarning() << "Не удалось загрузить файл Excel.";
        QMessageBox::warning(nullptr, "Ошибка загрузки файла", QString("Не удалось загрузить файл Excel.\nТаблица должна находиться в одной папке с приложением!\nИметь название UIP_PLC.xlsx \nЛист - Альбом_подключений_фильтр."));
        return false;
    }

    xlsx.selectSheet(sheetName);

    int rows = xlsx.dimension().lastRow();
    int cols = xlsx.dimension().lastColumn();
    qDebug()<<rows<<cols<<"EXCEL";

    //определяем нужные столбцы и их порядок
    QStringList requiredColumns = {"A", "B", "D", "C", "E", "F", "G", "H", "K", "U", "M", "O"};
    QStringList headerNames = {"Кабель", "Жила", "IP-адрес", "Источник ОУ (выш)", "Ист. ОУ (ниж)",
                               "Клемма и.", "Ист. модуль", "Тип модуля", "Адрес", "Значение",
                               "Цель ОУ (выш)", "Цель опис. вывода"};

    //загружаем заголовки
    headers = headerNames;

    //загружаем данные
    dataRows.clear();
    for (int row = 2; row <= rows; ++row) { //начинаем с 2 строки (пропускаем заголовки)
        QList<QString> rowData;
        for (const auto &col : requiredColumns) {
            int colIndex = QXlsx::CellReference(col + "1").column(); //получаем номер столбца
            rowData.append(xlsx.read(row, colIndex).toString());
        }
        dataRows.append(rowData);
    }

    emit layoutChanged(); //уведомляем о изменении данных
    return true;
}

bool ExcelModel::loadResultsData(const QString &filePath, const QString &sheetName)
{
    // Открываем файл Excel
    QXlsx::Document xlsx(filePath);
    if (!xlsx.load()) {
        qWarning() << "Не удалось загрузить файл:" << filePath;
        return false;
    }

    // Выбираем лист
    if (!xlsx.selectSheet(sheetName)) {
        qWarning() << "Лист не найден:" << sheetName;
        return false;
    }

    // Определяем нужные столбцы и их порядок для листа "Результат"
    QStringList requiredColumns = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "P", "Q", "R", "S"};
    QStringList headerNames = {
        "Ист. ОУ (выш)", "Тип модуля", "Адрес", "Цель ОУ (выш)", "Ц. опис. Вывода",
        "Ист. ОУ (выш) O", "Тип модуля O", "Адрес O", "Цель ОУ (выш) O", "Ц. опис. Вывода O",
        "Ист. ОУ (выш) AO", "Тип модуля AO", "Адрес AO", "Цель ОУ (выш) AO", "K1", "K2", "Min", "Max"
    };

    //загружаем заголовки
    headers = headerNames;
    // Очищаем данные
    dataRows.clear();

    // Получаем количество строк
    int rows = xlsx.dimension().lastRow();

    // Загружаем данные
    for (int row = 2; row <= rows; ++row) { // Начинаем с 2 строки (пропускаем заголовки)
        QList<QString> rowData;
        for (const auto &col : requiredColumns) {
            int colIndex = QXlsx::CellReference(col + "1").column(); // Получаем номер столбца
            rowData.append(xlsx.read(row, colIndex).toString());
        }
        dataRows.append(rowData);
    }

    qDebug() << "Загружено строк:" << dataRows.size();
    return true;
}


//метод для установки флага редактируемости ( + новый такой же метод, который бы блокировал запись??)
Qt::ItemFlags ExcelModel::flags(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }

    //проверяем, находится ли ячейка в столбце "Значение" (индекс 9)
    if (index.column() == 9) { //столбец "Значение"
        //получаем значение из столбца "Тип модуля" (индекс 7) для текущей строки
        QString moduleType = data(this->index(index.row(), 7), Qt::DisplayRole).toString();
        if (moduleType == "AI" || moduleType == "DI") {
            return QAbstractTableModel::flags(index); //только для чтения
        }
        //if (moduleType == "DO" && m_avaliable)
        return QAbstractTableModel::flags(index) | Qt::ItemIsEditable; //разрешаем редактирование
    }

    //остальные столбцы остаются только для чтения
    return QAbstractTableModel::flags(index);
}

//метод для сохранения изменённых данных в столбце "Значение"
bool ExcelModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || role != Qt::EditRole || index.column() != 9) { //остальные столбцы нельзя редактировать
        return false;
    }

    //получаем значение из столбца "Тип модуля" (индекс 7) для текущей строки
    QString moduleType = data(this->index(index.row(), 7), Qt::DisplayRole).toString();

    //проверяем, является ли тип модуля DO
    if (moduleType == "DO")
    {
        //разрешаем только значения 0 или 1
        QString stringValue = value.toString();
        if (stringValue != "0" && stringValue != "1") {
            QMessageBox::warning(nullptr, "Ошибка ввода",
                                 QString("Недопустимое значение в ячейке %1 (столбец %2). "
                                         "Для типа модуля 'DO' допустимы только значения 0 или 1.")
                                     .arg(index.row() + 1) //номер строки (смещаем на +1, так как индексы начинаются с 0)
                                     .arg(headers[index.column()])); //название столбца
            return false; //отменяем изменение данных
        }
    }
    else {
        //для других типов модулей проверяем, что введено число
        bool isNumber;
        value.toString().toUInt(&isNumber);
        if (!isNumber) {
            //получаем название столбца
            QString columnName = headers[index.column()]; // Используем заголовки из списка headers
            QMessageBox::warning(nullptr, "Ошибка ввода", QString("Недопустимое значение в ячейке %1(столбец %2). Ожидалось число.")
                                 .arg(index.row() + 1) //номер строки (смещаем на +1, так как индексы начинаются с 0)
                                 .arg(columnName));
            return false; //отменяем изменение данных
        }

    }

    //обновляем данные
    dataRows[index.row()][index.column()] = value.toString();
    emit dataChanged(index, index, {role});

    //уведомляем MainWindow об изменении значения
    emit valueChanged(index.row(), value.toString().toUInt());
    return true;
}
