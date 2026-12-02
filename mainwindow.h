#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QModbusTcpClient>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QSortFilterProxyModel>
#include <QListWidget>
#include <QPushButton>
#include <QComboBox>
#include <QLabel>
#include <QProgressBar>
#include <QDebug>
#include <QHash>
#include <QFutureWatcher>
#include <QtConcurrent>

#include "xlsxdocument.h"
#include "excelmodel.h"
#include "modbusworker.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

//cтруктура для хранения данных алгоритма
struct AlgorythmData {
    QString source;           // Ист. ОУ (выш)
    QString moduleType;       // Тип модуля
    QString address;          // Адрес (с битом)
    QString sourceSignal;     // Цель ОУ (выш)
    QString outputDescription;// Ц. опис. Вывода

    QString sourceO;          // Ист. ОУ (выш) Output (далее O)
    QString moduleTypeO;      // Тип модуля O
    QString addressO;         // Адрес O (с битом)
    QString sourceSignalO;    // Цель ОУ (выш) O
    QString outputDescriptionO; // Ц. опис. Вывода O
};

struct AOAlgorythmData {
    QString doSource;        // Ист. ОУ (выш) для DO
    int doBaseAddress;       // целая часть адреса DO
    int doBitIndex;          // бит DO
    quint16 doValue;         // текущее значение бита (0 или 1)

    QString aoSource;        // Цель ОУ (выш) для AO
    int aoAddress;           // адрес AO
    QString aoTag;           // датчик (например, P3001)
    double k1;               // шаг увеличения
    double k2;               // пороговое значение при остановке
    double minValue;         // минимум (например, 0)
    double maxValue;         // максимум (например, 65535)
    quint16 aoValue;         // текущее значение AO

    bool operator==(const AOAlgorythmData &other) const {
        return std::tie(doSource, doBaseAddress, doBitIndex) ==
               std::tie(other.doSource, other.doBaseAddress, other.doBitIndex);
    }
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    bool isWriteAllowed() const;

private slots:
    void onModeChanged(int index); //обработка изменения режима
    void storeReadValue(const QString &ip, const QString &moduleType, int address, quint16 value);
    void updateTableValue(const QString &ip, const QString &moduleType, int address, quint16 value);
    void processAlgorithmData(const QString &source, const QString &moduleType, const QString &address, quint16 value);
    void onDeviceUnreachable(const QString &ip);
    void onInitButtonToggled(bool checked);
    void onInitFinished(); //вызывается, когда загрузка закончена
    void setAlgoData(bool checked);

signals:
    void writeRequested(const QString &ip, const QString &moduleType, int address, quint16 value);
    void toggled(bool checked);
    void updateProgress(int value, const QString &text);

private:
    Ui::MainWindow *ui;

    //информационные  элементы для пользователя
    QLabel *statusDevice = nullptr, *infoLabel = nullptr, *readStatusLabel = nullptr, *writeStatusLabel = nullptr, *statusLabel = nullptr;
    QProgressBar *infoProgressBar = nullptr;    
    QProgressBar *progressBar;   //для отображения прогресса загрузки данных для алгоритмов
    QWidget *statusContainer; //контейнер для infoLabel и progressBar
    QPushButton *reconnectButton = nullptr, *initButton = nullptr, *initControlButton = nullptr, //кнопки переподключения и инициализации
    *setAlgoDataButton = nullptr, //инициализация данных из таблицы (один раз при старте)
    *setInitialValuesButton = nullptr, //кнопка для добавления начальных значений
    *statusButton = nullptr, //кнопка для отображения/скрытия статусов устройств
    *logButton = nullptr, *clearLogButton = nullptr; //кнопки для журнала и очистки журнала
    //список уникальных IP-адресов и соответствующих источников
    QMap<QString, QString> uniqueIPsWithSources;
    QMap<QString, QString> sourceToIpMap; // Ключ: Источник ОУ (выш), Значение: IP
    //для ProgressBar список всех ip-адресов и успешно подключенных
    QSet<QString> successDevice;
    QMap<QString, bool> m_deviceInitialized; // ip → активировано ли
    int allIP = 0;
    //поле для подсчёта активных клиентов
    int connectedDeviceCount = 0;
    int totalDeviceCount = 0;
    //журнал подключенных устройств
    void logConnectionStatus();
    void updateStatusLabel();
    //общее количество задач чтения и количество завершенных задач чтения
    int totalReadTasks = 0, completedReadTasks = 0;
    //общее количество задач чтения и количество завершенных задач чтения
    int totalWriteTasks = 0, completedWriteTasks = 0;
    QStringList ProgressBarMode = {"Info", "Read", "Write"};

    //обновление ProgressBar
    void updProgressBar(double progress, double done, QString mode);

    QStringList selectedSources; //для столбца "Источник ОУ (выш)"
    QStringList selectedTypes;   //для столбца "Тип модуля"
    QStringList selectedTargetSources;       //для столбца Цель ОУ (выш)
    QStringList selectedOutputDescriptions;  //для столбца Цель опис. Вывода

    //модель данных, отвечающая за обработку Excel таблицы
    ExcelModel *model;
    QSortFilterProxyModel *proxyModel; //прокси-модель для фильтрации
    QListWidget *sourceFilter; //выпадающий список для выбора источников
    //функция импорта изначальной таблицы
    void importTable();
    //добавление фильтрации для удобства
    void addFilter(QVBoxLayout *layout);
    void showFilterDialog(int column);
    //функция, отвечающая за применение фильтрации
    void applyFilter();
    //структура для хранения данных
    struct ModbusData {
        QString ip;          // IP-адрес
        QString moduleType;  // Тип модуля (AI, DI, AO, DO)
        int address;         // Адрес
        double value;        // Значение (по умолчанию 0)
    };
    QMap<QString, ModbusData> modbusDataMap; //карта данных для чтения и записи
    QMap<QString, QMap<int, quint16>> valueStorage; //хранилище текущих значений
    //инициализация для начальных значений
    void initializeModbusData();
    //распределение значений по таблице
    void distributeValuesToTable();
    //инициализация значений таблицы
    void initializeValueStorage();
    //обновление значений в хранилище
    void updateValueStorage(int row, quint16 newValue);
    void printModbusData() const;
    //отправка по одному значению
    void sendSingleRequest(const QString &ip, const QString &moduleType, int address, quint16 value);
    void addToRetryQueue(const QString &ip, int address, quint16 value);
    void processRetryQueue();
    //список клиентов Modbus
    QMap<QString, QModbusTcpClient*> modbusClients;
    //создаем клиентов для Modbus
    void createModbusClients();
    //функция чтобы оживить соединение программно
    void startKeepAliveForClient(QModbusTcpClient *client);
    //текущий режим работы (0 - чтение, 1 - запись, 2 - чтение + запись)
    int currentMode = 0;

    //список статусов подключений и список записей журнала
    QListWidget *statusList, *logList;
    //вспомогательные функции для работы с Modbus
    QListWidgetItem *findStatusItemByIp(QListWidget *list, const QString &ip) const;
    void updateStatusItem(QListWidgetItem *item, const QString &status) const;

    //выбор режима работы
    QComboBox *modeSelector;

    enum ModbusOperationMode {
        Wait,
        ReadOnly,    //только чтение
        WriteOnly,   //только запись
        ReadAndWrite, //чтение и запись
        AlgorithmMode //отработка алгоритмов (чтение + запись)
    };

    void updateInfoLabel(int mode);

    //структура для хранения задач записи
    struct WriteBatch {
        int startAddress; //начальный адрес
        QVector<quint16> values; //значения для записи
    };
    //мапа для хранения очереди записи
    QMap<QString, QList<WriteBatch>> writeQueue; //очередь записей (ключ - IP-адрес)
    QMap<QString, QThread*> modbusThreads;
    //метод добавления задач в очередь
    void addToWriteQueue(const QString &ip, const WriteBatch &batch);

    //для обновления данных от алгоритма
    void updateAlgorythmValue(const QString &ip, const QString &moduleType, int address, quint16 value);
    QMap<QString, QMap<int, quint16>> readValueStorage; //хранилище для данных, считанных из Modbus

    //таймер для периодического выполнения операций
    QTimer *operationTimer = nullptr;
    void performPeriodicOperations();

    //таймер для повтора отправки данных
    QTimer *retryTimer = nullptr;
    //функция, отправляющая и принимающая все данные из Modbus
    void sendAllToModbus();
    //переменная, для обозначения режима инициализации данных
    bool init = false;

    //функция для вывода журнала всех ошибок
    void logMessage(const QString &message);

    //хранилище для алгоритма: один вход (source+тип+адрес) может иметь несколько выходов
    QMultiMap<QString, AlgorythmData> algorythmStorage;
    QList<AOAlgorythmData> aoAlgorithms;
    //хранилище для предыдущих значений, чтобы в алгоритме отслеживать
    QMap<QString, QMap<int, quint16>> previousValues;
    //cледит за фоновым процессом
    QFutureWatcher<void> *initWatcher;
    //функция для алгоритмов
    void loadAlgorithmData();
    void loadAOAlgorithmData();

    //обработка данных алгоритма
    void processOutputDescription(const AlgorythmData &data,  quint16 newValue);
    //установить работу датчика для насоса
    void setWorkSignal(const QString &sourceO, const QString &addressO, bool on);
    void applyAOAlgorithm(const QString &doSource, int doBaseAddress, int doBitIndex, bool isWorkStarted);
    void handleAOAlgorithm(const AOAlgorythmData &algo, bool isWorkStarted);
    QMap<QString, QTimer*> aoRampTimers; //ключ: "source_baseAddress_bit" → таймер
    //таймер для плавного изменения параметра
    void startAORampIncrease(const AOAlgorythmData &algo); //увеличение
    void startAORampDecrease(const AOAlgorythmData &algo); //уменьшение

    void updateAOValue(const QString &aoIp, int aoAddress, quint16 value, const QString &event);
    void handleAORampStop(const AOAlgorythmData &algo);
    void stopTimerAndCleanup(const QString &timerKey);

    void stopAORamp(const QString &timerKey);
    AOAlgorythmData findAOAlgorithmByTimerKey(const QString &timerKey) const; //вспомогательный элемент для таймера
    AOAlgorythmData findAOAlgorithmByAddress(const QString &aoIp, int aoAddress) const;

    QMap<QString, QList<QPair<int, quint16>>> writeBuffer; // IP -> список пар (адрес, значение)
    //запись в буффер, если не получилось отправить сразу
    void addToWriteBuffer(const QString &ip, int address, quint16 value);

    QMap<QString, QThread*> modbusReaderThreads;
    QMap<QString, ModbusWorker*> modbusWorkers;
    quint16 assembleWordFromBits(const QString &ip, const QString &moduleType, int baseAddress);
    void updateReadStatus(const QString &ip, const QString &moduleType, int address, quint16 value);
    QMap<QString, int> algorithmDelays; // ключ: "Пуск", "Открыть" и т.д. → значение: мс
    //задержка срабатывания ответного сигнала
    void pauseSignal(int msec, const QString &signalType, std::function<void()> action);
    void handleAlgorithmResult(const QString &sourceIp,
                               const QString &moduleTypeO,
                               int baseAddressO,
                               quint16 newValue);
    void loadAlgorithmStatus(const AlgorythmData &data, int baseAddressO, int bitIndexO, quint16 value);
    void inAlgorithmStatus(const AlgorythmData &data, int baseAddress, int bitIndex);

    //флаг для безопасного отката правки ячейки без повторной обработки
    bool m_revertingEdit = false;

    //желаемое состояние инициализации (A5A5/0) для новых подключений
    bool m_hasDesiredInit = false;
    quint16 m_desiredInitValue = 0;

    //выставление начальных значений из таблицы
    ExcelModel valuesModel;
    void loadInitValuesData();
    bool lastSetMode;   //сохраняем тип значений
    QColor previousButtonColor;
    void updateButtonAfterSuccess(bool shouldSet);
    void restoreButtonAfterFailure();
    //проверка подключения устройств
    void checkDeviceInitStatusAndProceed(bool setMode);
    //слот для кнопки начальных значений
    void applyInitialValues(bool setMode);

    //текущее состояние видимости списка статусов
    bool m_statusesVisible = true;

    //индекс строк для быстрого обновления таблицы по ключу
    //  ключи:
    //   ip|AI|address
    //   ip|DI|base|bit
    //   ip|AO|address
    //   ip|DO|base|bit
    QHash<QString, QVector<int>> rowIndexMap;
    void buildRowIndex();
    static QString makeKeyAI(const QString &ip, int address) { return QString("%1|AI|%2").arg(ip).arg(address); }
    static QString makeKeyAO(const QString &ip, int address) { return QString("%1|AO|%2").arg(ip).arg(address); }
    static QString makeKeyDI(const QString &ip, int base, int bit) { return QString("%1|DI|%2|%3").arg(ip).arg(base).arg(bit); }
    static QString makeKeyDO(const QString &ip, int base, int bit) { return QString("%1|DO|%2|%3").arg(ip).arg(base).arg(bit); }
};

#endif // MAINWINDOW_H
