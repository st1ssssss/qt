#include "modbusworker.h"
#include <QDebug>
#include <QModbusDataUnit>
#include <QProcess>
#include <QtMath> // для qMin

ModbusWorker::ModbusWorker(const QString &ip,
                           const QMap<QString, QMap<int, quint16>> &valueStorage,
                           QObject *parent)
    : QObject(parent), m_ip(ip), m_valueStorage(valueStorage)
{
    m_client = new QModbusTcpClient(this);
    m_client->setConnectionParameter(QModbusDevice::NetworkAddressParameter, ip);
    m_client->setConnectionParameter(QModbusDevice::NetworkPortParameter, 502);
    m_client->setTimeout(1200);
    m_client->setNumberOfRetries(1);

    connect(m_client, &QModbusTcpClient::stateChanged, this, &ModbusWorker::onStateChanged);
}

ModbusWorker::~ModbusWorker()
{
    //останавливаем периодические таймеры
    if (m_timer) {
        m_timer->stop();
        m_timer->deleteLater();
        m_timer = nullptr;
    }
    if (m_writeTimer) {
        m_writeTimer->stop();
        m_writeTimer->deleteLater();
        m_writeTimer = nullptr;
    }

    //завершаем TCP-пробу и связанные таймеры
    cleanupProbe(); // останавливает timeout и закрывает сокет
    if (m_probeTimeout) {
        m_probeTimeout->stop();
        m_probeTimeout->deleteLater();
        m_probeTimeout = nullptr;
    }
    if (m_probeCooldown) {
        m_probeCooldown->stop();
        m_probeCooldown->deleteLater();
        m_probeCooldown = nullptr;
    }

    // Отключаем и закрываем Modbus‑клиент
    if (m_client && m_client->state() == QModbusDevice::ConnectedState) {
        m_client->disconnectDevice();
    }
    // m_client имеет родителя this, удалится автоматически
}

void ModbusWorker::start()
{
    connectToServer();

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &ModbusWorker::onTimeout);
    m_timer->start(1000); // Читаем раз в секунду

    m_writeTimer = new QTimer(this);
    connect(m_writeTimer, &QTimer::timeout, this, &ModbusWorker::processWriteQueue);
}

//проверка доступности ip-адреса
bool isDeviceReachable(const QString &ip) {
    QProcess pingProcess;
    pingProcess.start("ping", QStringList() << "-n" << "1" << ip); //для Windows, под Linux будет иначе
    pingProcess.waitForFinished();
    bool reachable = (pingProcess.exitCode() == 0);

    qDebug() << "[ModbusWorker] Проверка доступности:" << ip << (reachable ? "Доступен" : "Недоступен");

    return reachable;
}

void ModbusWorker::connectToServer()
{
    if (m_client->state() == QModbusDevice::ConnectedState) {
        return; // уже подключён
    }

    QString ip = m_client->connectionParameter(QModbusDevice::NetworkAddressParameter).toString();

    //если идёт предыдущая проба — не запускаем вторую
    if (m_probeInFlight) {
        return;
    }
    //если кулдаун активен — подождём его завершения
    if (m_probeCooldown && m_probeCooldown->isActive()) {
        return;
    }

    qDebug() << "[ModbusWorker] TCP-проба доступности:" << ip << "порт 502";

    //стартуем асинхронную TCP-пробу порта
    m_probeInFlight = true;
    if (m_probeSocket) {
        m_probeSocket->deleteLater();
        m_probeSocket = nullptr;
    }
    m_probeSocket = new QTcpSocket(this);

    //таймаут пробы (короткий)
    if (!m_probeTimeout) {
        m_probeTimeout = new QTimer(this);
        m_probeTimeout->setSingleShot(true);
    }
    m_probeTimeout->disconnect();
    connect(m_probeTimeout, &QTimer::timeout, this, [this, ip]() {
        if (m_probeSocket && m_probeSocket->state() != QAbstractSocket::ConnectedState) {
            qWarning() << "[ModbusWorker] Проба TCP истекла по таймауту для" << ip;
            if (m_probeSocket) {
                m_probeSocket->abort();
            }
            cleanupProbe();
            //включаепм кулдаун и повторим позже
            if (!m_probeCooldown) {
                m_probeCooldown = new QTimer(this);
                m_probeCooldown->setSingleShot(true);
            }
            m_probeCooldown->start(5000);
            connect(m_probeCooldown, &QTimer::timeout, this, &ModbusWorker::connectToServer, Qt::UniqueConnection);
            emit deviceUnreachable(ip);
        }
    });

    //успешное подключение TCP-пробы
    connect(m_probeSocket, &QTcpSocket::connected, this, [this, ip]() {
        qDebug() << "[ModbusWorker] TCP-проба успешна для" << ip << "— подключаем Modbus-клиента";
        cleanupProbe();
        if (!m_client->connectDevice()) {
            emit errorOccurred(ip, "Не удалось установить соединение");
        }
    });

    //ошибка TCP-пробы
    connect(m_probeSocket, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), this, [this, ip](QAbstractSocket::SocketError) {
        qWarning() << "[ModbusWorker] TCP-проба: узел недоступен" << ip;
        cleanupProbe();
        if (!m_probeCooldown) {
            m_probeCooldown = new QTimer(this);
            m_probeCooldown->setSingleShot(true);
        }
        m_probeCooldown->start(5000);
        connect(m_probeCooldown, &QTimer::timeout, this, &ModbusWorker::connectToServer, Qt::UniqueConnection);
        emit deviceUnreachable(ip);
    });

    m_probeSocket->connectToHost(ip, 502);
    m_probeTimeout->start(800); // короткий таймаут пробы

}

void ModbusWorker::onStateChanged(QModbusDevice::State state)
{
    if (state == QModbusDevice::ConnectedState) {
        qDebug() << "[ModbusWorker] Подключено к:" << m_ip;
        //sendInitializationValue(m_ip);
        emit connected(m_ip);
        //если есть накопленные записи — запустим обработку сразу
        if (!m_writeQueue.isEmpty()) {
            processWriteQueue();
        }
    } else if (state == QModbusDevice::UnconnectedState) {
        qDebug() << "[ModbusWorker] Отключено от:" << m_ip;
        emit disconnected(m_ip);
        //через таймер пробуем переподключиться
        QTimer::singleShot(5000, this, &ModbusWorker::connectToServer);
    }
}

//отправка значения A5A5 по адресу 2000 для заданного клиента
void ModbusWorker::sendInitializationValue(const QString &ip)
{
    //отправляем 0 по адресу 2000 при успешном подключении
    quint16 initValue = static_cast<quint16>(0);//(0xA5A5);
    QModbusDataUnit writeUnit(QModbusDataUnit::HoldingRegisters, 2000, 1);
    writeUnit.setValue(0, initValue);

    auto reply = m_client->sendWriteRequest(writeUnit, 1); // ID устройства = 1
    if (!reply) {
        qWarning() << "[ModbusWorker] Не удалось отправить инициализационный запрос для IP:" << m_ip;
        return;
    }

    connect(reply, &QModbusReply::finished, this, [this, reply, ip, initValue]() {
        if (reply->error() != QModbusDevice::NoError) {
            qWarning() << "[ModbusWorker] Ошибка инициализации для IP:" << ip
                       << "Ошибка:" << reply->errorString();
            emit initializationFailed(ip, reply->errorString());
        } else {
            qDebug() << "[ModbusWorker] Устройство инициализировано успешно для IP:" << ip;
            emit initializationSuccessful(ip);
        }
        reply->deleteLater();
    });
}

void ModbusWorker::onTimeout()
{
    if (m_client->state() != QModbusDevice::ConnectedState)
        return;

    //дополнительно читаем регистр 2000 (инициализация), чтобы отразить состояние A5A5/0
    QModbusDataUnit unit2000(QModbusDataUnit::HoldingRegisters, 2000, 1);
    if (auto reply2000 = m_client->sendReadRequest(unit2000, 1)) {
        connect(reply2000, &QModbusReply::finished, this, [this, reply2000]() {
            if (reply2000->error() == QModbusDevice::NoError) {
                const QModbusDataUnit result = reply2000->result();
                if (result.valueCount() >= 1) {
                    emit initRegisterRead(m_ip, result.value(0));
                }
            }
            reply2000->deleteLater();
        });
    }
    //ищем все AI и DI адреса для этого IP
    QList<QPair<QString, int>> addressesToRead;

    for (auto it = m_valueStorage.begin(); it != m_valueStorage.end(); ++it) {
        QString key = it.key();
        QStringList parts = key.split("_");
        if (parts.size() < 2 || parts[0] != m_ip)
            continue;

        QString moduleType = parts[1];
        if (moduleType == "AI" || moduleType == "DI") {
            for (const auto &address : it.value().keys())
                addressesToRead.append({moduleType, address});
        }
    }

    if (addressesToRead.isEmpty())
        return;

    //сортируем адреса
    std::sort(addressesToRead.begin(), addressesToRead.end(),
              [](const QPair<QString, int> &a, const QPair<QString, int> &b) {
                  return a.second < b.second;
              });

    //группируем в непрерывные диапазоны
    QList<QList<QPair<QString, int>>> ranges;
    QList<QPair<QString, int>> currentRange;

    for (const auto &item : addressesToRead) {
        if (currentRange.isEmpty() || item.second == currentRange.last().second + 1) {
            currentRange.append(item);
        } else {
            ranges.append(currentRange);
            currentRange.clear();
            currentRange.append(item);
        }
    }
    if (!currentRange.isEmpty())
    {
        ranges.append(currentRange);
    }

    //сохраняем диапазоны и запускаем последовательную отправку
    m_currentRanges = ranges;
    m_currentRangeIdx = 0;
    m_rangesActive = true;
    sendNextRange();
}

void ModbusWorker::sendNextRange()
{
    if (!m_rangesActive) return;
    if (m_currentRangeIdx < 0 || m_currentRangeIdx >= m_currentRanges.size()) {
        m_rangesActive = false;
        m_currentRanges.clear();
        m_currentRangeIdx = -1;
        return;
    }

    const auto range = m_currentRanges.at(m_currentRangeIdx);
    if (range.isEmpty()) {
        m_currentRangeIdx++;
        QTimer::singleShot(0, this, &ModbusWorker::sendNextRange);
        return;
    }

    int startAddress = range.first().second;
    int count = range.size();

    QModbusDataUnit unit(QModbusDataUnit::HoldingRegisters, startAddress, count);
    auto reply = m_client->sendReadRequest(unit, 1);

    if (!reply) {
        m_currentRangeIdx++;
        QTimer::singleShot(0, this, &ModbusWorker::sendNextRange);
        return;
    }

    connect(reply, &QModbusReply::finished, this, [this, reply, startAddress, count, range]() {
        if (reply->error() == QModbusDevice::NoError) {
            const QModbusDataUnit result = reply->result();
            int valuesToRead = qMin<int>(count, result.valueCount());
            for (int i = 0; i < valuesToRead; ++i) {
                int actualAddress = startAddress + i;
                quint16 value = result.value(i);
                QString moduleType = range[i].first;
                emit readFinished(m_ip, moduleType, actualAddress, value);
            }
        } else {
            emit errorOccurred(m_ip, reply->errorString());
        }
        reply->deleteLater();
        m_currentRangeIdx++;
        QTimer::singleShot(0, this, &ModbusWorker::sendNextRange);
    });
}

void ModbusWorker::cleanupProbe()
{
    m_probeInFlight = false;
    if (m_probeTimeout) {
        m_probeTimeout->stop();
    }
    if (m_probeSocket) {
        m_probeSocket->disconnectFromHost();
        m_probeSocket->deleteLater();
        m_probeSocket = nullptr;
    }
}

QModbusTcpClient* ModbusWorker::getClient()
{
    return m_client;
}


void ModbusWorker::writeValue(int address, quint16 value)
{
    qDebug() << "[ModbusWorker] Запрос на запись для IP:" << m_ip << "по адресу:" << address << "значение:" << value;

    //схлопывание: если в очереди уже есть запись для этого адреса — обновим её значение и не дублируем
    for (int i = m_writeQueue.size() - 1; i >= 0; --i) {
        if (m_writeQueue[i].address == address) {
            if (m_writeQueue[i].values.isEmpty()) {
                m_writeQueue[i].values.append(value);
            } else {
                m_writeQueue[i].values[0] = value;
            }
            if (m_client->state() == QModbusDevice::ConnectedState) {
                // запустим обработку
                processWriteQueue();
            }
            return;
        }
    }

    //если записи не было — добавим новую
    WriteTask task;
    task.address = address;
    task.values.append(value);
    m_writeQueue.append(task);

    if (m_client->state() == QModbusDevice::ConnectedState) {
        processWriteQueue();
    }
}

void ModbusWorker::processWriteQueue()
{
    if (m_client->state() != QModbusDevice::ConnectedState || m_writeQueue.isEmpty()) {
        return;
    }

    WriteTask task = m_writeQueue.takeFirst();

    QModbusDataUnit unit(QModbusDataUnit::HoldingRegisters, task.address, task.values.size());
    for (int i = 0; i < task.values.size(); ++i) {
        unit.setValue(i, task.values[i]);
    }

    auto reply = m_client->sendWriteRequest(unit, 1); // ID устройства = 1
    if (!reply) {
        qWarning() << "[ModbusWorker] Не удалось отправить запрос на запись.";
        m_writeQueue.prepend(task); // вернём в начало очереди
        return;
    }
    //проверяем: адрес 2000? И первое значение (для случая size > 1)
    bool isTargetAddress = (task.address == 2000);
    quint16 writtenValue = task.values.first(); //для 2000 пишем одно значение

    connect(reply, &QModbusReply::finished, this, [this, reply, task, isTargetAddress, writtenValue]() {
        if (reply->error() != QModbusDevice::NoError) {
            QString errorString = reply->errorString();
            qWarning() << "[ModbusWorker] Ошибка записи для IP:" << m_ip
                       << "Адрес:" << task.address
                       << "Ошибка:" << errorString;

            //сигнал только если это адрес 2000
            if (isTargetAddress) {
                emit write2000Failed(m_ip, writtenValue, errorString);
            }

            m_writeQueue.prepend(task);
        } else {            
            qDebug() << "[ModbusWorker] Успешная запись для IP:" << m_ip
                     << "по адресу:" << task.address
                     << "значение:" << writtenValue;

            //сигнал успеха
            if (isTargetAddress) {
                emit write2000Successful(m_ip, writtenValue);
            }
        }
        reply->deleteLater();
    });

    //планируем следующую запись, если есть ещё задачи
    if (!m_writeQueue.isEmpty()) {
        m_writeTimer->start(500); // или другое значение
        qDebug() << "[ModbusWorker] Восстанавливаем очередь записей";
    } else {
        m_writeTimer->stop();
    }
}
