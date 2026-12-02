#ifndef MODBUSWORKER_H
#define MODBUSWORKER_H

#include <QObject>
#include <QModbusTcpClient>
#include <QTimer>
#include <QMap>
#include <QStringList>
#include <QTcpSocket>
#include <QList>


class ModbusWorker : public QObject
{
    Q_OBJECT

public:
    explicit ModbusWorker(const QString &ip,
                          const QMap<QString, QMap<int, quint16>> &valueStorage,
                          QObject *parent = nullptr);
    ~ModbusWorker();

    QModbusTcpClient* getClient(); //получение клиента для того, чтобы записывать

public slots:
    void start(); //начинаем регулярное чтение
    //void onWriteRequested(int address, quint16 value); // Для записи извне
    void processWriteQueue();
    void writeValue(int address, quint16 value);

signals:
    void connected(const QString &ip);
    void disconnected(const QString &ip);
    void deviceUnreachable(const QString &ip);
    void readFinished(const QString &ip, const QString &moduleType, int address, quint16 value);
    void initRegisterRead(const QString &ip, quint16 value);
    void errorOccurred(const QString &ip, QString error);
    //сигнал о успешной инициализации
    void initializationSuccessful(const QString &ip);
    void initializationFailed(const QString &ip, QString error);

    void write2000Successful(const QString &ip, quint16 value);
    void write2000Failed(const QString &ip, quint16 value, const QString &error);

private slots:
    void onStateChanged(QModbusDevice::State state);
    void onTimeout();
    void sendNextRange();

private:
    QString m_ip;
    QModbusTcpClient *m_client = nullptr;
    QTimer *m_timer = nullptr;
    QTimer *m_writeTimer = nullptr;
    QMap<QString, QMap<int, quint16>> m_valueStorage;

    void connectToServer();
    void cleanupProbe();

    //отправка А5А5 по адресу 2000 для каждого подключенного клиента
    void sendInitializationValue(const QString &ip);

    //структура для хранения задачи на запись
    struct WriteTask {
        int address;
        QVector<quint16> values;
    };
    QList<WriteTask> m_writeQueue; // очередь задач на запись

    bool m_initializationSent = false;
    int m_operationMode = 0;
    void sendWriteRequest(int address, quint16 value);

    //неблокирующая TCP-проба доступности порта 502
    QTcpSocket *m_probeSocket = nullptr;
    QTimer *m_probeTimeout = nullptr;
    QTimer *m_probeCooldown = nullptr;
    bool m_probeInFlight = false;

    //последовательное чтение диапазонов per‑IP
    QList<QList<QPair<QString, int>>> m_currentRanges;
    int m_currentRangeIdx = -1;
    bool m_rangesActive = false;
};

#endif // MODBUSWORKER_H
