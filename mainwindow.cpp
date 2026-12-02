#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "xlsxdocument.h"
#include "customheaderstyle.h"
#include "customproxymodel.h"
#include "tabledelegate.h"
#include "math.h"

#include <QtDebug>
#include <QDialog>
#include <QLineEdit>
#include <QSettings>
#include <QList>
#include <QMap>
#include <QThread>
#include <QTimer>
#include <QProcess>
#include <QPointer>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    setWindowTitle("Обмен данными между таблицей и Modbus");

    //инициализация таймера для обработки очереди повторных попыток
    retryTimer = new QTimer(this);
    retryTimer->setInterval(30000); //интервал 30 секунд
    connect(retryTimer, &QTimer::timeout, this, &MainWindow::processRetryQueue);
    retryTimer->start();

    //номер версии
    QLabel *version = new QLabel("Версия ПО: AMIE.KM_Taimir_10510.KM_510TM_ssisp.0.002.260319",centralWidget());  //"Версия ПО: AMIE.KM_Taimir_871.KM_871TM_ssisp.0.002.250529
    version->setAlignment(Qt::AlignRight);
    ui->verticalLayout->insertWidget(0,version);

    //создание выбора режима
    modeSelector = new QComboBox(centralWidget());
    modeSelector->addItems({"Выберите режим...", "Чтение из Modbus и запись в таблицу", "Запись из таблицы в Modbus", "Чтение из Modbus и запись из таблицы в Modbus", "Отработка алгоритмов"});
    modeSelector->setStyleSheet("QComboBox { padding: 10px; font-size: 16pt; }");
    ui->buttonLayout->addWidget(modeSelector);
    //modeSelector->setVisible(false); //изначально кнопка скрыта

    initButton = new QPushButton("Инициализировать данные в таблице", centralWidget());
    initButton->setStyleSheet("QPushButton { background-color: #87CEFA; padding: 10px; font-size: 16pt; }");
    initButton->setVisible(false); //по умолчанию скрыта
    initButton->setMaximumWidth(400);

    //подключаем сигнал нажатия кнопки к слоту
    //connect(initButton, &QPushButton::clicked, this, &MainWindow::sendAllToModbus);

    //кнопка иницализации начальных значений листов для алгоритмов
    setAlgoDataButton = new QPushButton("Инициализировать\nлисты\nдля алгоритмов");
    setAlgoDataButton->setCheckable(true); //делает её тумблером
    setAlgoDataButton->setChecked(false); //начальное состояние — не нажата
    setAlgoDataButton->setMaximumWidth(150);
    setAlgoDataButton->setMinimumHeight(52);
    setAlgoDataButton->setStyleSheet("QPushButton { font-weight: bold; background-color: #ddb9ed; color: #564e59; border: 1px solid #aca8ad; padding: 5px; border-radius: 3px;}"
                                          "QPushButton:checked { background-color: #d0d6d3; }");
    ui->buttonLayout->addWidget(setAlgoDataButton);
    setAlgoDataButton->setVisible(false); //скрыта по умолчанию
    connect(setAlgoDataButton, &QPushButton::clicked, this, &MainWindow::setAlgoData);
    //параллельная работа функций
    initWatcher = new QFutureWatcher<void>(this);
    connect(initWatcher, &QFutureWatcher<void>::finished, this, &MainWindow::onInitFinished);

    //кнопка отправки начальных значений в режиме алгоритмов
    setInitialValuesButton = new QPushButton("Установить\nначальные\nзначения", this);
    setInitialValuesButton->setCheckable(true); //делает её тумблером
    setInitialValuesButton->setChecked(false); //начальное состояние — не нажата
    lastSetMode = true; //по умолчанию — следующая команда: "установка"
    setInitialValuesButton->setMaximumWidth(120);
    setInitialValuesButton->setMinimumHeight(50);
    setInitialValuesButton->setStyleSheet("QPushButton { font-weight: bold; background-color: #d6ffec; color: #595c55; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}"
                                          "QPushButton:checked { background-color: #aebaad;}"); //f5e9e9;
    ui->buttonLayout->addWidget(setInitialValuesButton);
    setInitialValuesButton->setVisible(false); // скрыта по умолчанию true
    connect(setInitialValuesButton, &QPushButton::clicked, this, [this]() {
        bool setData = lastSetMode; //bool setData = setInitialValuesButton->isChecked();
        qDebug() << "[DEBUG] setData (режим действия) =" << setData;

        //меняем текст на "выполняется..."
        setInitialValuesButton->setText("Идет\nустановка\nзначений...");

        setInitialValuesButton->setStyleSheet(
                    "QPushButton { font-weight: bold; background-color: #e0e0e0; color: #595c55; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}");
        setInitialValuesButton->setEnabled(false); // предотвращаем повторное нажатие
        //проверка A5A5
        checkDeviceInitStatusAndProceed(setData); // ← передаём setData
    });

    //кнопка отправки инициализирующего запись значения в контроллер
    initControlButton = new QPushButton("Отправить 0xA5A5\nпо адресу 2000", this);
    initControlButton->setCheckable(true); //делает её тумблером
    initControlButton->setChecked(false);  //начальное состояние — не нажата
    initControlButton->setMaximumWidth(120);
    initControlButton->setMinimumHeight(50);
    initControlButton->setStyleSheet("font-weight: bold; background-color: #d1ecf1; color: #0c5460; border: 1px solid #b8dbdd; border-radius: 4px;");
    ui->buttonLayout->addWidget(initControlButton);
    initControlButton->setVisible(false);

    connect(initControlButton, &QPushButton::toggled, this, &MainWindow::onInitButtonToggled);

    progressBar = new QProgressBar(this);
    progressBar->setRange(0, 100);
    progressBar->setValue(0);
    progressBar->setTextVisible(true);
    progressBar->setFormat("Инициализация... %p%");
    progressBar->setVisible(false); // изначально скрыт

    connect(this, &MainWindow::updateProgress, this,
            [this](int val, const QString &txt) {
                progressBar->setValue(val);
                progressBar->setFormat(txt + " (%p%)");
            },
            Qt::QueuedConnection);

    //информационная строка для чтения
    infoLabel = new QLabel("Инфо: Ожидается выбор режима...", centralWidget());
    infoLabel->setAlignment(Qt::AlignLeft);
    infoLabel->setStyleSheet("QLabel { font-size: 14pt; }");
    //ui->verticalLayout->insertWidget(2,infoLabel);

    //создаём контейнер для переключения
    statusContainer = new QWidget(this);
    auto *layout = new QHBoxLayout(statusContainer);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(infoLabel);
    layout->addWidget(progressBar);

    //вставляем контейнер в verticalLayout на нужную позицию
    ui->verticalLayout->insertWidget(2, statusContainer);

    //ProgressBar для информации
    infoProgressBar = new QProgressBar(centralWidget());
    infoProgressBar->setRange(0, 100); //минимальное и максимальное значение
    infoProgressBar->setValue(0);      //начальное значение
    ui->verticalLayout->addWidget(infoProgressBar);
    infoProgressBar->setVisible(false);

    //информационная строка для чтения
    readStatusLabel = new QLabel("Подождите, идет инициализация прочитанных данных...", centralWidget());
    readStatusLabel->setAlignment(Qt::AlignCenter);
    readStatusLabel->setVisible(false); //по умолчанию скрыта
    ui->labelLayout->addWidget(readStatusLabel);

    //информационная строка для записи (если выбран режим чтения и записи)
    writeStatusLabel = new QLabel("Запись производится по изменению значений в таблице. Начните вводить данные в таблицу для запуска записи...", centralWidget());
    writeStatusLabel->setAlignment(Qt::AlignCenter);
    writeStatusLabel->setVisible(false); //по умолчанию скрыта
    ui->labelLayout->addWidget(writeStatusLabel);

    importTable();

    statusDevice = new QLabel("Статусы устройств:",centralWidget());
    ui->deviceLayout->addWidget(statusDevice);
    statusButton = new QPushButton("Скрыть статусы устройств", this);
    statusButton->setFixedWidth(165);
    ui->deviceLayout->addWidget(statusButton);
    statusDevice->setVisible(false);
    statusButton->setVisible(false);

    //QListWidget для отображения статуса устройств
    statusList = new QListWidget(centralWidget());
    statusList->setFixedHeight(155); //ограничиваем высоту списка
    ui->verticalLayout->addWidget(statusList); //добавляем список в главный layout
    statusList->setVisible(false);

    statusLabel = new QLabel("", centralWidget());
    ui->verticalLayout->addWidget(statusLabel); //добавляем надпись в главный layout
    statusLabel->setVisible(false);

    logButton = new QPushButton("Журнал", this);
    logButton->setStyleSheet("QPushButton { background-color: #d6f09e; padding: 10px; font-size: 14pt; }");
    ui->verticalLayout->addWidget(logButton);

    logList = new QListWidget(this);
    logList->setVisible(false); //изначально скрыт
    logList->setFixedHeight(200); //ограничиваем высоту списка
    ui->verticalLayout->addWidget(logList);

    //кнопка "Очистить журнал"
    clearLogButton = new QPushButton("Очистить журнал", this);
    clearLogButton->setStyleSheet("QPushButton { background-color: #ff8a82; color: white; padding: 5px; }");
    ui->verticalLayout->addWidget(clearLogButton);

    //подключаем сигналы
    //подключение слота для обработки изменения режима
    connect(modeSelector, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onModeChanged);
    //подключаем сигнал кнопки к слоту для отображения/скрытия журнала
    connect(logButton, &QPushButton::clicked, this, [this]() {
        logList->setVisible(!logList->isVisible());
        if(logButton->text() == "Журнал") logButton->setText("Скрыть журнал");
        else logButton->setText("Журнал");
    });
    //подключаем сигнал кнопки к слоту для отображения/скрытия состояния устройств
    connect(statusButton, &QPushButton::clicked, this, [this]() {
        m_statusesVisible = !statusList->isVisible();
        statusList->setVisible(m_statusesVisible);
        if (m_statusesVisible) {
            statusButton->setText("Скрыть статусы устройств");
            statusDevice->setText("Статусы устройств:");
        } else {
            statusButton->setText("Показать статусы устройств");
            statusDevice->setText("Статусы устройств скрыты.");
        }
    });
    //слот для очистки журнала
    connect(clearLogButton, &QPushButton::clicked, this, [this]() {
        logList->clear();
    });
}

MainWindow::~MainWindow()
{
    // Останавливаем системные таймеры
    if (retryTimer) {
        retryTimer->stop();
        retryTimer->deleteLater();
        retryTimer = nullptr;
    }

    //завершаем все потоки на подключение
    //останавливаем и удаляем reader'ов (чтение)
    for (auto it = modbusWorkers.begin(); it != modbusWorkers.end(); ++it) {
        QThread *thread = modbusReaderThreads[it.key()];
        if (thread) {
            thread->quit(); // попросим поток завершиться
            thread->wait(); // ждём завершения
            delete thread;  // удаляем поток
        }
    }
    modbusWorkers.clear();
    modbusReaderThreads.clear();

    //завершаем все сессии
    for (auto it = modbusClients.begin(); it != modbusClients.end(); ++it) {
        it.value()->disconnectDevice();
        delete it.value();
    }
    modbusClients.clear();

    successDevice.clear();
    //очищаем мапы источников
    uniqueIPsWithSources.clear();
    sourceToIpMap.clear();

    //очистка хранилищ данных
    valueStorage.clear();
    readValueStorage.clear();
    previousValues.clear();

    qDeleteAll(aoRampTimers);
    aoRampTimers.clear();

    delete ui;
}

void MainWindow::updateInfoLabel(int mode)
{
    QString infoText;

    switch (mode) {
        case Wait:
            infoText = "Инфо: Ожидание выбора режима работы...";
            break;
        case ReadOnly:
            infoText = "Режим: Только чтение\n"
                       "Чтение Modbus-данных происходит каждую секунду.\n";
            break;
        case WriteOnly:
            infoText = "Режим: Только запись\n"
                       "Запись производится при изменении значения в таблице.\n";
            break;
        case ReadAndWrite:
            infoText = "Инфо: Чтение происходит каждую секунду.\n"
                       "Запись — при изменении данных в таблице.\n";
            break;
        case AlgorithmMode:
            infoText = "Инфо: Чтение каждую секунду. Запись выполняется по изменению данных в соответствии со сценарием.\n"
                       "Алгоритмы реагируют на события и запускают действия.\n";
            break;
    }

    infoLabel->setText(infoText);
}

void MainWindow::logMessage(const QString &message)
{
    //получаем текущую дату и время
    QDateTime currentDateTime = QDateTime::currentDateTime();
    QString timestamp = currentDateTime.toString("dd.MM.yyyy hh:mm:ss");

    //формируем сообщение с временной отметкой
    QString logEntry = QString("[%1] %2").arg(timestamp).arg(message);

    //добавляем сообщение в QListWidget
    QListWidgetItem *item = new QListWidgetItem(logEntry);
    logList->addItem(item);

    //прокручиваем список вниз, чтобы видеть последние сообщения
    logList->scrollToBottom();

    // Ограничиваем размер журнала, чтобы не тормозил UI (пока до 1000 строк)
    const int maxItems = 1000;
    while (logList->count() > maxItems) {
        delete logList->takeItem(0);
    }
}

void MainWindow::onModeChanged(int index)
{
    currentMode = index;
    // Обновляем информацию о режиме
    updateInfoLabel(currentMode);

    // Пересоздаём клиентов только если выбран режим чтения/записи/алгоритмы
    if (currentMode != Wait) {
        // Кнопка A5A5 только в режимах с записью
        initControlButton->setVisible(currentMode != ReadOnly);
        statusDevice->setVisible(true);
        statusButton->setVisible(true);
        statusList->setVisible(m_statusesVisible);
        statusLabel->setVisible(true);
        if (m_statusesVisible) {
            statusButton->setText("Скрыть статусы устройств");
            statusDevice->setText("Статусы устройств:");
        } else {
            statusButton->setText("Показать статусы устройств");
            statusDevice->setText("Статусы устройств скрыты.");
        }

        createModbusClients(); // создаём клиентов, если их ещё нет или обновились данные

        readStatusLabel->setText("Производится чтение данных...");
        writeStatusLabel->setText("Начните изменять данные для записи...");
        // Обновляем интерфейс в зависимости от режима
        writeStatusLabel->setVisible(currentMode != ReadOnly);
        readStatusLabel->setVisible(currentMode != WriteOnly);
    }
    else
    {
        initControlButton->setVisible(false);
        writeStatusLabel->setVisible(false);
        readStatusLabel->setVisible(false);
        statusDevice->setVisible(false);
        statusButton->setVisible(false);
        statusList->setVisible(false);
        statusLabel->setVisible(false);
    }
    if (currentMode == AlgorithmMode) {
        setAlgoDataButton->setVisible(true);
        if(setAlgoDataButton->isChecked())
        {
            setInitialValuesButton->setVisible(true);
            readStatusLabel->setText("Ожидание получения входных сигналов...");
            writeStatusLabel->setText("Ожидание ответного изменения значений...");
        }
        else
        {
            readStatusLabel->setText("Ожидание процесса инициализации...");
            writeStatusLabel->setText("Ожидание процесса инициализации...");
            QMessageBox::information(this, "Инициализируйте данные алгоритмов",
                                     "Перед работой в режиме алгоритмов необходимо инициализировать данные.\n"
                                     "Пожалуйста, нажмите кнопку инициализации листов для алгоритма и ожидайте сообщения.");
        }
    }
    else
    {
        setInitialValuesButton->setVisible(false);
    }

}

void MainWindow::setAlgoData(bool checked)
{
    Q_UNUSED(checked);

    //скрываем infoLabel, показываем progressBar
    infoLabel->setVisible(false);
    progressBar->setVisible(true);
    progressBar->setValue(0);

    setAlgoDataButton->setText("Подождите,\nидет инициализация...");
    readStatusLabel->setText("Идет процесс инициализации...");
    writeStatusLabel->setText("");
    setAlgoDataButton->setEnabled(false); // предотвратим повторное нажатие

    // Запускаем загрузку в фоновом потоке
    QFuture<void> future = QtConcurrent::run([this]() {
        emit updateProgress(10, " Чтение данных о значениях...");
        loadInitValuesData();
        emit updateProgress(33, " Чтение начальных значений...");
        loadAlgorithmData();
        emit updateProgress(70, " Чтение алгоритмов...");
        loadAOAlgorithmData();
        emit updateProgress(100, " Готово");
    });

    logMessage("Загружено начальных значений: " + QString::number(valuesModel.rowCount()));
    logMessage("Загружено записей для алгоритма: " + QString::number(algorythmStorage.size()));

    initWatcher->setFuture(future);
}

void MainWindow::onInitFinished()
{
    //это вызывается в главном потоке — можно менять UI
    setAlgoDataButton->setText("Листы\nдля алгоритмов\nинициализированы");
    QMessageBox::information(this, "Данные для алгоритмов инициализированы",
                             "Инициализация завершена. "
                             "\nПожалуйста, убедитесь что A5A5 отправлено в контроллер для дальнейшей работы записи - проверьте статусы устройств на наличие"
                             "\nвозможности активации записи в контроллер.\nЗатем для установки начальных значений из таблицы нажмите соответствующую кнопку.");

    //после завершения
    progressBar->setVisible(false);
    infoLabel->setVisible(true);
    setInitialValuesButton->setVisible(true);
    readStatusLabel->setText("Ожидание получения входных сигналов...");
    writeStatusLabel->setText("Ожидание ответного изменения значений...");
}

void MainWindow::onInitButtonToggled(bool checked)
{
    qDebug() << "[onInitButtonToggled] checked =" << checked; //проверка нажатия
    int address = 2000;
    quint16 value;
    QString buttonText;
    QString styleSheet;

    if (checked) {
        // Переключено "включено" -> отправляем A5A5
        value = 0xA5A5;
        buttonText = "Отправить 0\nпо адресу 2000";
        styleSheet = "font-weight: bold; background-color: #d4edda; color: #155724; border: 1px solid #c3e6cb; border-radius: 4px;";
        qDebug() << "[InitButton] Включено: отправляем 0xA5A5";
    } else {
        // Переключено "выключено" -> отправляем 0
        value = 0;
        buttonText = "Отправить 0xA5A5\nпо адресу 2000";
        styleSheet = "font-weight: bold; background-color: #d1ecf1; color: #0c5460; border: 1px solid #b8dbdd; border-radius: 4px;";
        qDebug() << "[InitButton] Выключено: отправляем 0";
    }

    // Обновляем текст и стиль кнопки
    initControlButton->setText(buttonText);
    initControlButton->setStyleSheet(styleSheet);

    // Сохраняем желаемое состояние инициализации для будущих подключений
    m_hasDesiredInit = true;
    m_desiredInitValue = value;

    // 🔁 Отправляем на ВСЕ подключенные устройства
    for (auto it = modbusWorkers.begin(); it != modbusWorkers.end(); ++it) {
        QString ip = it.key();
        ModbusWorker *worker = it.value();

        Q_UNUSED(worker); // будет использовано через addToWriteQueue

        WriteBatch batch;
        batch.startAddress = address;
        batch.values.append(value);

        addToWriteQueue(ip, batch);

        qDebug() << "[InitButton] Отправлено значение:" << QString::number(value, 16).toUpper()
                 << "по адресу" << address << "для IP:" << ip;
    }
}

void MainWindow::importTable(){

    //cоздаём модель данных
    model = new ExcelModel(this);

    //загружаем данные из Excel
    if (!model->loadSpecFromExcel("UIP_PLC.xlsx", "Альбом_подключений_фильтр")) {     //, "Альбом_подключений_фильтр_1"))
        qWarning() << "Ошибка при загрузке данных из Excel.";
        infoLabel->setText("Ошибка при загрузке данных из Excel...\nТаблица должна находиться в одной папке с приложением!\nИметь название UIP_PLC.xlsx!\nЛист - Альбом_подключений_фильтр.");
        logMessage("Ошибка при загрузке данных из Excel...Таблица должна иметь название UIP_PLC.xlsx! Лист - Альбом_подключений_фильтр.");
        return;
    }

    //инициализируем данные для чтения и записи
    initializeModbusData();
    //printModbusData();
    //распределяем значения по таблице
    distributeValuesToTable();

    //инициализируем хранилище значений
    initializeValueStorage();

    connect(model, &ExcelModel::valueChanged, this, &MainWindow::updateValueStorage);
    //создаём прокси-модель для фильтрации
    proxyModel = new CustomProxyModel(this);
    proxyModel->setSourceModel(model);
    proxyModel->setFilterKeyColumn(3); //фильтруем по столбцу "Источник ОУ (выш)" (индекс 3)

    //создаём QTableView и устанавливаем модель
    QTableView *tableView = new QTableView(centralWidget());
    tableView->setModel(proxyModel);

    //создаем кастомный заголовок
    CustomHeaderView *headerView = new CustomHeaderView(Qt::Horizontal, tableView);
    tableView->setHorizontalHeader(headerView);

    //подключаем сигнал клика к слоту
    connect(headerView, &CustomHeaderView::filterButtonClicked, this, [this](int column) {
        showFilterDialog(column);
    });

    //настройка заголовка таблицы
    headerView->setStretchLastSection(true);
    headerView->setDefaultAlignment(Qt::AlignCenter | Qt::AlignVCenter);

    //применяем кастомный стиль
    headerView->setStyle(new CustomHeaderStyle(headerView->style()));

    //настройка ширины столбцов
    tableView->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents); // Автоматическая настройка ширины
    tableView->horizontalHeader()->setStretchLastSection(true); //последний столбец растягивается

    //растягиваем столбцы по ширине окна
    for (int col = 0; col < tableView->model()->columnCount(); ++col) {
            if (col != 1 && col != 4 && col != 5 && col != 6 && col != 10) {
                tableView->horizontalHeader()->setSectionResizeMode(col, QHeaderView::Stretch); //растягиваем остальные столбцы
            }
    }

    //создаём и устанавливаем делегат для центрирования текста
    TableDelegate *delegate = new TableDelegate(this);
    delegate->setEditGuard([this](const QModelIndex &index) -> int {
        // 0 - разрешить, 1 - запрещено (только чтение), 2 - требуется A5A5 - редактор только для столбца "Значение" и типов AO/DO, и только если A5A5 уже отправлен
        if (index.column() != 9) return 0;
        // Важно: index относится к proxyModel -> маппим к исходной модели
        QModelIndex sourceIdx = proxyModel->mapToSource(index);
        if (!sourceIdx.isValid()) return 1;
        QString moduleType = model->index(sourceIdx.row(), 7).data().toString();
        if (moduleType != "AO" && moduleType != "DO") return 0;
        QString ip = model->index(sourceIdx.row(), 2).data().toString();
        if (currentMode == ReadOnly || currentMode == Wait) return 1;
        //нет соединения с устройством
        if (!successDevice.contains(ip)) return 3;
        return m_deviceInitialized.value(ip, false) ? 0 : 2;
    });
    tableView->setItemDelegate(delegate);
    //добавляем таблицу в компоновщик
    ui->commonLayout->addWidget(tableView);

    // Строим индекс строк для быстрого обновления
    buildRowIndex();
}

//функция для меню фильтрации
void MainWindow::showFilterDialog(int column)
{
    //создаем файл настроек, чтобы запоминать ранее выбранные значения
    QSettings settings("KM", "univers_ssisp");
    //создаем диалоговое окно для пользователя
    QDialog dialog(this);
    dialog.setWindowTitle("Фильтр по столбцу");

    QVBoxLayout *dialogLayout = new QVBoxLayout(&dialog);
    //начинаем формировать список из данных для фильтрации
    QStringList uniqueValues;
    QListWidget *listWidget = new QListWidget();

    if (column == 3) { //фильтр по "Источник ОУ (выш)"
        for (int row = 0; row < model->rowCount(); ++row) {
            QString source = model->index(row, column).data().toString();
            if (!source.isEmpty() && !uniqueValues.contains(source)) {
                uniqueValues.append(source);
            }
        }
        //добавляем все уникальные значения в список
        foreach (const QString &value, uniqueValues) {
            QListWidgetItem *item = new QListWidgetItem(value);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            bool isChecked = settings.value(value, true).toBool();
            item->setCheckState(isChecked ? Qt::Checked : Qt::Unchecked);
            listWidget->addItem(item);
        }
        //обработчик изменения состояния чекбоксов
        connect(listWidget, &QListWidget::itemChanged, [&, uniqueValues](QListWidgetItem *item) {
            settings.setValue(item->text(), item->checkState() == Qt::Checked); //сохраняем состояние
        });

    } else if (column == 7) { //фильтр по "Тип модуля"
        uniqueValues << "AO" << "AI" << "DO" << "DI"; //предопределённые типы модулей

        //добавляем значения в список
        foreach (const QString &value, uniqueValues) {
            QListWidgetItem *item = new QListWidgetItem(value);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            bool isChecked = settings.value(value, true).toBool();
            item->setCheckState(isChecked ? Qt::Checked : Qt::Unchecked);
            listWidget->addItem(item);
        }

        //обработчик изменения состояния чекбоксов
        connect(listWidget, &QListWidget::itemChanged, [&, uniqueValues](QListWidgetItem *item) {
            settings.setValue(item->text(), item->checkState() == Qt::Checked);//сохраняем состояние
        });
    } else if (column == 10) { //фильтр по "Цель ОУ (выш)"
        for (int row = 0; row < model->rowCount(); ++row) {
            QString target = model->index(row, column).data().toString();
            if (!target.isEmpty() && !uniqueValues.contains(target)) {
                uniqueValues.append(target);
            }
        }
        foreach (const QString &value, uniqueValues) {
            QListWidgetItem *item = new QListWidgetItem(value);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            bool isChecked = settings.value(value, true).toBool();
            item->setCheckState(isChecked ? Qt::Checked : Qt::Unchecked);
            listWidget->addItem(item);
        }
        connect(listWidget, &QListWidget::itemChanged, [&, uniqueValues](QListWidgetItem *item) {
            settings.setValue(item->text(), item->checkState() == Qt::Checked); //сохраняем состояние
        });
    }

    if (column == 3) {
        QPushButton *hideUnavailableBtn = new QPushButton("Скрыть недоступные устройства");
        hideUnavailableBtn->setStyleSheet("QPushButton { background-color: #e6e1e2; padding: 5px; }");
        dialogLayout->addWidget(hideUnavailableBtn);
        connect(hideUnavailableBtn, &QPushButton::clicked, this, [this, listWidget]() {
            bool anyHidden = false;
            bool anyMapped = false;
            for (int i = 0; i < listWidget->count(); ++i) {
                QListWidgetItem *item = listWidget->item(i);
                QString source = item->text();
                QString ip = sourceToIpMap.value(source);
                if (!ip.isEmpty()) {
                    anyMapped = true;
                    if (!successDevice.contains(ip)) {
                        item->setHidden(true);
                        item->setCheckState(Qt::Unchecked); //если устройство недоступно, его не выбираем
                        anyHidden = true;
                    }
                }
            }
            if (!anyMapped) {
                QMessageBox::information(this, "Фильтр",
                                         "Статусы подключений ещё недоступны (подключения не установлены).");
            } else if (!anyHidden) {
                QMessageBox::information(this, "Фильтр", "Все устройства доступны.");
            }
        });
    }

    //добавляем полученные чекбоксы в диалоговое окно
    dialogLayout->addWidget(listWidget);

    //вспомогательные кнопки для удобства
    QLineEdit *searchBox = new QLineEdit();
    searchBox->setPlaceholderText("Поиск...");
    dialogLayout->addWidget(searchBox);

    connect(searchBox, &QLineEdit::textChanged, [listWidget](const QString &text) {
        for (int i = 0; i < listWidget->count(); ++i) {
            QListWidgetItem *item = listWidget->item(i);
            bool visible = item->text().contains(text, Qt::CaseInsensitive);
            item->setHidden(!visible);
        }
    });

    QPushButton *applyButton = new QPushButton("Применить");
    applyButton->setStyleSheet("QPushButton { background-color: #bdffd2; padding: 5px; }");
    dialogLayout->addWidget(applyButton);

    //применение фильтрации по выбранным критериям
    connect(applyButton, &QPushButton::clicked, [&, column, listWidget]() {
        if (column == 3) { //столбец "Источник ОУ (выш)"
            selectedSources.clear();
            for (int i = 0; i < listWidget->count(); ++i) {
                QListWidgetItem *item = listWidget->item(i);
                if (item->checkState() == Qt::Checked) {
                    selectedSources.append(item->text());
                }
            }

            proxyModel->setFilterKeyColumn(column); //устанавливаем столбец для фильтрации
            applyFilter();

        } else if (column == 7) { //столбец "Тип модуля"
            selectedTypes.clear();
            for (int i = 0; i < listWidget->count(); ++i) {
                QListWidgetItem *item = listWidget->item(i);
                if (item->checkState() == Qt::Checked) {
                    selectedTypes.append(item->text());
                }
            }

            proxyModel->setFilterKeyColumn(column); //устанавливаем столбец для фильтрации
            applyFilter();
        } else if (column == 10) { //столбец "Цель ОУ (выш)"
            selectedTargetSources.clear();
            for (int i = 0; i < listWidget->count(); ++i) {
                QListWidgetItem *item = listWidget->item(i);
                if (item->checkState() == Qt::Checked) {
                    selectedTargetSources.append(item->text());
                }
            }
            proxyModel->setFilterKeyColumn(column);
            applyFilter();
        }

        dialog.accept();
    });

    QPushButton *checkAllButton = new QPushButton("Выбрать все");
    checkAllButton->setStyleSheet("QPushButton { background-color: #c5d6e3; }");
    dialogLayout->addWidget(checkAllButton);

    connect(checkAllButton, &QPushButton::clicked, [listWidget, column]() {
        for (int i = 0; i < listWidget->count(); ++i) {
            QListWidgetItem *item = listWidget->item(i);
            // Для "Источник ОУ (выш)" выбираем только видимые (с учётом Поиска и "Скрыть недоступные")
            if (column == 3) {
                if (!item->isHidden()) {
                    item->setCheckState(Qt::Checked);
                }
            } else {
                item->setCheckState(Qt::Checked);
            }
        }
    });

    QPushButton *resetButton = new QPushButton("Сбросить");
    resetButton->setStyleSheet("QPushButton { background-color: #ff8a82; color: white; padding: 5px; }");
    dialogLayout->addWidget(resetButton);

    connect(resetButton, &QPushButton::clicked, [listWidget]() {
        for (int i = 0; i < listWidget->count(); ++i) {
            QListWidgetItem *item = listWidget->item(i);
            item->setCheckState(Qt::Unchecked);
        }
    });

    dialog.setMinimumSize(300, 400);
    dialog.exec();
}

//функция, которая применяет фильтр
void MainWindow::applyFilter()
{
    QString sourcesRegex;
    QString typesRegex;
    QString targetsRegex;

    //если все "Источники ОУ (выш) не пусты"
    auto buildAlternation = [](const QStringList &values) -> QString {
        if (values.isEmpty()) return QString();
        QStringList escaped;
        escaped.reserve(values.size());
        for (const QString &v : values) {
            escaped.append(QRegularExpression::escape(v));
        }
        return "(" + escaped.join("|") + ")";
    };

    //если все "Источники ОУ (выш) не пусты"
    if (!selectedSources.isEmpty()) {
        sourcesRegex = buildAlternation(selectedSources);
    }

    if (!selectedTypes.isEmpty()) {
        typesRegex = buildAlternation(selectedTypes);
    }

    if (!selectedTargetSources.isEmpty()) {
        targetsRegex = buildAlternation(selectedTargetSources);
    }

    // формируем шаблон с тремя сегментами: source;type;target
    QStringList parts;
    parts << sourcesRegex << typesRegex << targetsRegex;
    // удалять пустые нельзя — порядок сегментов важен для прокси
    proxyModel->setFilterRegularExpression(parts.join(";"));

    //игнорируем регистр при фильтрации
    proxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void MainWindow::updateStatusLabel()
{
    if (!statusLabel) return;
    QString txt = QString("Подключено устройств: %1 / %2").arg(successDevice.size()).arg(totalDeviceCount);
    statusLabel->setText(txt);
    statusLabel->setVisible(currentMode != Wait);
}


//функция инициализации данных
void MainWindow::initializeModbusData()
{
    for (int row = 0; row < model->rowCount(); ++row) {
        QString ip = model->index(row, 2).data().toString();       //столбец "IP-адрес"
        QString moduleType = model->index(row, 7).data().toString(); //столбец "Тип модуля"
        QString addressStr = model->index(row, 8).data().toString(); //столбец "Адрес"

        //проверяем, что тип модуля поддерживается
        if (moduleType == "AI" || moduleType == "DI" || moduleType == "AO" || moduleType == "DO") {
            bool ok = false;
            int address = 0;

            //если тип модуля DO или DI, извлекаем целую часть адреса
            if (moduleType == "DO" || moduleType == "DI") {
                QStringList parts = addressStr.split(".");
                if (parts.size() >= 1) {
                    address = parts[0].toInt(&ok); // Берём только целую часть адреса
                }
            } else {
                //для AI и AO используем полный адрес как есть
                address = addressStr.toInt(&ok);
            }

            if (!ok || address < 0) {
                qWarning() << "Некорректный адрес в строке:" << row + 1;
                logMessage(QString("Некорректный адрес в строке: %1").arg(row + 1));
                continue;
            }

            //формируем уникальный ключ
            QString key = QString("%1_%2").arg(ip).arg(address);

            //если такой ключ уже существует, пропускаем
            if (modbusDataMap.contains(key)) {
                continue;
            }

            //создаем структуру данных
            ModbusData data;
            data.ip = ip;
            data.moduleType = moduleType;
            data.address = address;
            data.value = 0.0; //начальное значение

            //добавляем данные в карту
            modbusDataMap[key] = data;
        }
    }

    qDebug() << "Инициализировано записей:" << modbusDataMap.size();
}

//функция распределения данных в таблицу - все нули
void MainWindow::distributeValuesToTable()
{
    for (int row = 0; row < model->rowCount(); ++row) {
        QString ip = model->index(row, 2).data().toString();       //столбец "IP-адрес"
        QString moduleType = model->index(row, 7).data().toString(); //столбец "Тип модуля"
        QString addressStr = model->index(row, 8).data().toString(); //столбец "Адрес"

        //извлекаем целую часть адреса
        int baseAddress = 0;
        if (moduleType == "DO" || moduleType == "DI") {
            QStringList parts = addressStr.split(".");
            if (parts.size() >= 1) {
                baseAddress = parts[0].toInt();
            }
        } else {
            baseAddress = addressStr.toInt();
        }

        //формируем ключ для поиска в карте данных
        QString key = QString("%1_%2").arg(ip).arg(baseAddress);

        //находим данные в карте
        if (!modbusDataMap.contains(key)) {
            continue;
        }

        ModbusData data = modbusDataMap[key];

        //обновляем значение в таблице
        QModelIndex valueIndex = model->index(row, 9); //столбец "Значение"
        if (moduleType == "AO" || moduleType == "AI") {
            //для AO и AI просто записываем значение
            model->setData(valueIndex, data.value, Qt::EditRole);
        } else if (moduleType == "DO" || moduleType == "DI") {
            //для DO и DI извлекаем значение бита
            QStringList parts = addressStr.split(".");
            if (parts.size() >= 2) {
                int bitIndex = parts[1].toInt(); //индекс бита (дробная часть адреса)
                bool bitValue = (static_cast<int>(data.value) & (1 << bitIndex)) != 0;

                //записываем значение бита в таблицу
                model->setData(valueIndex, bitValue ? 1 : 0, Qt::EditRole);
            }
        }
    }
}

void MainWindow::initializeValueStorage()
{
    //проходим по всем записям в modbusDataMap
    for (auto it = modbusDataMap.begin(); it != modbusDataMap.end(); ++it) {
        const ModbusData &data = it.value();

        //формируем ключ для хранилища
        QString key = QString("%1_%2").arg(data.ip).arg(data.moduleType);

        //преобразуем значение в quint16
        quint16 value = static_cast<quint16>(data.value); //начальное значение из modbusDataMap

        //обновляем хранилище
        valueStorage[key][data.address] = value;

        //инициализируем previousValues начальным значением 0 (хранилище для алгоритмов)
        previousValues[key][data.address] = 0;
    }
    //подсчитываем общее количество задач чтения
    for (auto it = valueStorage.begin(); it != valueStorage.end(); ++it) {
        QString key = it.key();
        QStringList parts = key.split("_");
        if (parts.size() < 2) continue;

        QString moduleType = parts[1];
        if (moduleType == "AI" || moduleType == "DI") {
            totalReadTasks += it.value().size(); //количество адресов для данного IP и типа модуля
        }
        else
        {
            totalWriteTasks += it.value().size(); //количество адресов для данного IP и типа модуля
        }
    }
    qDebug() << "Хранилище инициализировано.";
    qDebug()<<"Общее количество задач чтения: "<<totalReadTasks;
    qDebug()<<"Общее количество задач записи: "<<totalWriteTasks;
}

void MainWindow::updateValueStorage(int row, quint16 newValue)
{
    QString ip = model->index(row, 2).data().toString();       //столбец "IP-адрес"
    QString moduleType = model->index(row, 7).data().toString(); //столбец "Тип модуля"
    QString addressStr = model->index(row, 8).data().toString(); //столбец "Адрес"

    QString src = uniqueIPsWithSources[ip];

    // Блокируем запись ТОЛЬКО для AO/DO, если не отправлено A5A5 (в режимах записи)
    if (!m_revertingEdit
        && currentMode != ReadOnly && currentMode != Wait
        && (moduleType == "AO" || moduleType == "DO")) {
        bool allowed = m_deviceInitialized.value(ip, false);
        if (!allowed) {
            // Определяем предыдущее показанное значение и откатываем ячейку
            int baseAddrTmp = 0;
            int bitIdxTmp = -1;
            if (moduleType == "DO" || moduleType == "DI") {
                QStringList parts = addressStr.split(".");
                if (parts.size() >= 1) baseAddrTmp = parts[0].toInt();
                if (parts.size() >= 2) bitIdxTmp = parts[1].toInt();
            } else {
                baseAddrTmp = addressStr.toInt();
            }
            QString keyTmp = QString("%1_%2").arg(ip).arg(moduleType);
            quint16 prevWord = valueStorage[keyTmp].value(baseAddrTmp, 0);
            quint16 prevCell = prevWord;
            if ((moduleType == "DO" || moduleType == "DI") && bitIdxTmp != -1) {
                prevCell = ((prevWord & (1 << bitIdxTmp)) != 0) ? 1 : 0;
            }
            QModelIndex valueIndex = model->index(row, 9);
            m_revertingEdit = true;
            model->setData(valueIndex, prevCell, Qt::EditRole);
            m_revertingEdit = false;
            writeStatusLabel->setText(QString("Запись заблокирована для %1 (%2). Отправьте A5A5 по кнопке.")
                                       .arg(src.isEmpty() ? ip : src).arg(ip));
            return;
        }
    }
    //извлекаем целую часть адреса
    int baseAddress = 0;
    int bitIndex = -1; //индекс бита (дробная часть адреса) - для целых адресов остается -1
    if (moduleType == "DO" || moduleType == "DI")
    {
        QStringList parts = addressStr.split(".");
        if (parts.size() >= 1)
        {
            baseAddress = parts[0].toInt();
        }
        if (parts.size() >= 2)
        {
            bitIndex = parts[1].toInt(); //битовая часть адреса
        }
    }
    else
    {
        baseAddress = addressStr.toInt();
    }

    //формируем ключ для хранилища
    QString key = QString("%1_%2").arg(ip).arg(moduleType);

    //если это DO, обновляем значение бита
    if ((moduleType == "DO" || moduleType == "DI") && bitIndex != -1) {
        //получаем текущее значение из хранилища
        quint16 currentValue = valueStorage[key].value(baseAddress, 0);

        //очищаем старое значение бита
        currentValue &= ~(1 << bitIndex);

        //устанавливаем новое значение бита
        if (newValue > 0) { //если новое значение больше 0, устанавливаем бит
            currentValue |= (1 << bitIndex);
        }

        //обновляем хранилище
        valueStorage[key][baseAddress] = currentValue;
        //разделение на DO и DI
        if (moduleType == "DO")
        {
            qDebug() << "Значение DO обновлено в хранилище:" << key << baseAddress << currentValue;
            logMessage("Значение DO обновлено в хранилище:"+key+ " " +QString::number(baseAddress)+ " " + QString::number(currentValue));
            if (currentMode != ReadOnly && currentMode != Wait)
            {
                //добавляем задачу в очередь
                WriteBatch batch;
                batch.startAddress = baseAddress;
                batch.values.append(currentValue);
                addToWriteQueue(ip, batch);
                writeStatusLabel->setText(QString("Последнее изменённое значение DO: %1 по адресу %2 (прибор %3).")
                                                                     .arg((currentValue & (1 << bitIndex)) ? "1" : "0")
                                                                     .arg(addressStr)
                                                                     .arg(src));
            }

        }
    }
    else
    {
        //для AO просто обновляем значение
        valueStorage[key][baseAddress] = newValue;
        if (moduleType == "AO")
        {
            if (currentMode != ReadOnly && currentMode != Wait)
            {
                qDebug() << "Значение AO обновлено в хранилище:" << key << baseAddress << newValue;
                //добавляем задачу в очередь
                WriteBatch batch;
                batch.startAddress = baseAddress;
                batch.values.append(newValue);
                addToWriteQueue(ip, batch);
                writeStatusLabel->setText(QString("Последнее изменённое значение AO: %1 по адресу %2 (прибор %3).")
                                                                     .arg(newValue)
                                                                     .arg(baseAddress)
                                                                     .arg(src));
            }
        }
    }
}

bool MainWindow::isWriteAllowed() const
{
    //разрешаем запись, если хотя бы одно устройство активировано
    return m_deviceInitialized.values().contains(true);
}

////проверка доступности ip-адреса
//bool isDeviceReachable(const QString &ip) {
//    QProcess pingProcess;
//    pingProcess.start("ping", QStringList() << "-n" << "1" << ip); //для Windows, под Linux будет иначе
//    pingProcess.waitForFinished();
//    return pingProcess.exitCode() == 0;
//}

void MainWindow::onDeviceUnreachable(const QString &ip)
{
    QListWidgetItem *item = findStatusItemByIp(statusList, ip);
    if (item) {
        item->setText(QString("Недоступен %1 (%2)").arg(ip).arg(uniqueIPsWithSources.value(ip)));
        item->setForeground(Qt::red);
    }

    logMessage(QString("[PING] Устройство %1 (%2) недоступно.").arg(ip).arg(uniqueIPsWithSources.value(ip)));
}

//вспомогательная функция для отображения ошибки
QString errorToString(QModbusDevice::Error error)
{
    switch (error) {
    case QModbusDevice::NoError:
        return "NoError";
    case QModbusDevice::ReadError:
        return "ReadError";
    case QModbusDevice::WriteError:
        return "WriteError";
    case QModbusDevice::ConnectionError:
        return "ConnectionError";
    case QModbusDevice::ConfigurationError:
        return "ConfigurationError";
    case QModbusDevice::TimeoutError:
        return "TimeoutError";
    case QModbusDevice::ProtocolError:
        return "ProtocolError";
    case QModbusDevice::ReplyAbortedError:
        return "ReplyAbortedError";
    case QModbusDevice::UnknownError:
        return "UnknownError";
    default:
        return "UndefinedError";
    }
}

QMap<QString, QList<QPair<int, quint16>>> retryQueue; //очередь повторных попыток

//функция по созданию клиентов Modbus
void MainWindow::createModbusClients()
{
        for (int row = 0; row < model->rowCount(); ++row) {
            QString ip = model->index(row, 2).data().toString(); //столбец "IP-адрес" (индекс 2)
            QString src = model->index(row, 3).data().toString(); //столбец "Источник ОУ (выш)"
            if (!ip.isEmpty() && !uniqueIPsWithSources.contains(ip)) {
                uniqueIPsWithSources[ip] = src;
                sourceToIpMap[src] = ip;
                //добавляем элемент в statusList
                QListWidgetItem *item = new QListWidgetItem(tr("Подключение к %1...").arg(ip), statusList);
                item->setData(Qt::UserRole, ip); //сохраняем IP-адрес в данных элемента
                statusList->addItem(item);
                totalDeviceCount++;
            }
        }
        //создаем клиента и поток для каждого уникального IP-адреса
        for (const QString &ip : uniqueIPsWithSources.keys()) {
            if (!modbusWorkers.contains(ip)) {
                QThread *thread = new QThread(this);

                // --- Worker для чтения ---
                ModbusWorker *reader = new ModbusWorker(ip, valueStorage);//,client);
                reader->moveToThread(thread);

                connect(thread, &QThread::started, reader, &ModbusWorker::start);
                connect(reader, &ModbusWorker::connected, this, [this, ip](const QString &) {
                    QString source = uniqueIPsWithSources.value(ip);
                    qDebug() << "[MainWindow] Клиент подключен:" << ip;
                    if(!successDevice.contains(ip))
                    {
                        successDevice.insert(ip);
                        connectedDeviceCount++;
                    }
                    logConnectionStatus();
                    logMessage(QString("Соединение с %1 (%2) установлено.").arg(source).arg(ip));
                    QListWidgetItem *item = findStatusItemByIp(statusList, ip);
                    if (item) {
                        updateStatusItem(item, QString("Соединение с %1 (%2) установлено.").arg(source).arg(ip));                        
                        updateStatusLabel();
                        item->setForeground(Qt::black); // сброс цвета на дефолт
                    }
                    //если требуется инициализация (A5A5/0) — отправим сразу при подключении
                    if (m_hasDesiredInit) {
                        WriteBatch initBatch;
                        initBatch.startAddress = 2000;
                        initBatch.values.append(m_desiredInitValue);
                        addToWriteQueue(ip, initBatch);
                        qDebug() << "[InitOnConnect] Отправлено" << QString::number(m_desiredInitValue, 16).toUpper()
                                 << "по адресу 2000 для IP:" << ip;
                    }
                    //моментально обработаем накопленные повторные попытки для этого IP
                    if (retryQueue.contains(ip) && !retryQueue[ip].isEmpty()) {
                        auto tasks = retryQueue[ip];
                        for (const auto &task : tasks) {
                            int address = task.first;
                            quint16 value = task.second;
                            qDebug() << "[RetryNow] Повторная отправка для" << ip << "адрес" << address << "значение" << value;
                            sendSingleRequest(ip, "", address, value);
                        }
                        retryQueue[ip].clear();
                    }
                });
                connect(reader, &ModbusWorker::disconnected, this, [this, ip](const QString &) {
                    qDebug() << "[MainWindow] Клиент отключен:" << ip;
                    m_deviceInitialized[ip] = false; // блокируем запись до повторной инициализации
                    if (successDevice.contains(ip))
                    {
                        successDevice.remove(ip);
                        connectedDeviceCount--;
                    }
                    logConnectionStatus();
                    updateStatusLabel();
                    QString source = uniqueIPsWithSources.value(ip);
                    logMessage(QString("Устройство отключено:  %1 (%2)!").arg(source).arg(ip));
                    QListWidgetItem *item = findStatusItemByIp(statusList, ip);
                    if (item) {
                        updateStatusItem(item, QString("Ошибка подключения %1 (%2)").arg(source).arg(ip));
                    }
                });

                connect(reader, &ModbusWorker::write2000Successful, this, [this, ip](const QString &, quint16 value) {
                    QString source = uniqueIPsWithSources.value(ip);
                    QListWidgetItem *item = findStatusItemByIp(statusList, ip);

                    if (value == 0xA5A5) {
                        m_deviceInitialized[ip] = true;
                        if (item) {
                            updateStatusItem(item, QString("🟢 Активирована возможность записи в контроллер %1 (%2): устройство подключено.").arg(source).arg(ip));
                            item->setForeground(Qt::darkGreen);
                        }
                        logMessage(QString("✅ Устройство %1 (%2): активирована возможность записи (0xA5A5)").arg(source).arg(ip));
                    } else if (value == 0) {
                        m_deviceInitialized[ip] = false;
                        if (item) {
                            updateStatusItem(item, QString("Остановлена запись в %1 (%2). Устройство подключено.").arg(source).arg(ip));
                            item->setForeground(Qt::darkGray);
                        }
                        logMessage(QString("⏹ Устройство %1 (%2): недоступно для записи (0)").arg(source).arg(ip));
                    }
                });

                connect(reader, &ModbusWorker::write2000Failed, this, [this, ip](const QString &, quint16 value, const QString &error) {
                    QString source = uniqueIPsWithSources.value(ip);
                    QListWidgetItem *item = findStatusItemByIp(statusList, ip);
                    QString valStr = (value == 0xA5A5) ? "0xA5A5" : "0";

                    if (item) {
                        updateStatusItem(item, QString("❌ Ошибка %1 %2 (%3)").arg(valStr).arg(source).arg(ip));
                        item->setForeground(Qt::darkRed);
                    }
                    logMessage(QString("❗ Ошибка записи %1 в устройство %2 (%3): %4").arg(valStr).arg(source).arg(ip).arg(error));
                });

                // лямбда: принимает все аргументы сигнала readFinished
                connect(reader, &ModbusWorker::readFinished, this, [this, ip](const QString &,//receivedIP,
                                                                              const QString &moduleType,
                                                                              int address,
                                                                              quint16 value) {
                    //Q_UNUSED(receivedIP); // используем захваченный ip из capture
                    //показать статус чтения
                    updateReadStatus(ip, moduleType, address, value);
                    //сохранить прочитанное значение
                    storeReadValue(ip, moduleType, address, value);
                });
                //читаем регистр 2000: обновляем разрешение записи при внешних изменениях
                connect(reader, &ModbusWorker::initRegisterRead, this, [this](const QString &sigIp, quint16 value) {
                    bool allowed = (value == 0xA5A5);
                    if (m_deviceInitialized.value(sigIp, false) != allowed) {
                        m_deviceInitialized[sigIp] = allowed;
                        
                        QListWidgetItem *item = findStatusItemByIp(statusList, sigIp);
                        if (item) {
                            QString source = uniqueIPsWithSources.value(sigIp);
                            if (allowed) {
                                updateStatusItem(item, QString("🟢 Активирована возможность записи в контроллер %1 (%2): устройство подключено.").arg(source).arg(sigIp));
                                item->setForeground(Qt::darkGreen);
                            } else {
                                updateStatusItem(item, QString("⏹ Устройство %1 (%2): недоступно для записи (0)").arg(source).arg(sigIp));
                                item->setForeground(Qt::red);
                            }
                        }
                    }
                });

                connect(reader, &ModbusWorker::errorOccurred, this, [this, ip](const QString &, const QString &error) {
                    logMessage(QString("Ошибка Modbus (чтение): %1 - %2").arg(ip).arg(error));
                });

                connect(reader, &ModbusWorker::deviceUnreachable, this, [this](const QString &ip) {
                    onDeviceUnreachable(ip);
                });

                thread->start();
                modbusReaderThreads[ip] = thread;
                modbusWorkers[ip] = reader;
                }
        }
}

void MainWindow::logConnectionStatus()
{
    QDateTime now = QDateTime::currentDateTime();
    QString timestamp = now.toString("dd.MM.yyyy hh:mm:ss");

    QString message = QString("[%1] Количество подключенных устройств: %2/%3")
                      .arg(timestamp)
                      .arg(successDevice.size())
                      .arg(totalDeviceCount);

    //добавляем в logList
    QListWidgetItem *item = new QListWidgetItem(message);
    item->setForeground(Qt::darkGreen); // например, зелёный цвет для статуса
    logList->addItem(item);

    updateStatusLabel();
}

//заготовка под всевозможные ProgressBar
void MainWindow::updProgressBar(double progress, double done, QString mode)
{
    if (mode == "Info")
    {
        infoProgressBar->setRange(0, done);
        infoProgressBar->setValue(progress);
        //если все задачи завершены, скрываем ProgressBar
        if (progress >= done) infoProgressBar->setVisible(false);
    }
}

//вспомогательный метод для поиска элемента в statusList по IP-адресу
QListWidgetItem *MainWindow::findStatusItemByIp(QListWidget *list, const QString &ip) const
{
    for (int i = 0; i < list->count(); ++i) {
        QListWidgetItem *item = list->item(i);
        if (item->data(Qt::UserRole).toString() == ip) {
            return item;
        }
    }
    return nullptr;
}

//метод для обновления статуса элемента в statusList
void MainWindow::updateStatusItem(QListWidgetItem *item, const QString &status) const
{
    if (!item) return;

    QString ip = item->data(Qt::UserRole).toString();

    //формируем новое сообщение с учетом типа
    QString newStatus = status;
    if (status.contains("Ошибка подключения", Qt::CaseInsensitive)) newStatus += ". Подробности в журнале.";

    item->setText(newStatus);

    //цвет фона в зависимости от статуса
    if (newStatus.contains("Подключено", Qt::CaseInsensitive)) {
        item->setBackground(QColor(144, 238, 144)); //зелёный фон для успешного сообщения
    } else if (newStatus.contains("Ошибка подключения", Qt::CaseInsensitive)) {
        item->setBackground(QColor(248, 175, 175)); //розовый фон для ошибок
    } else if (newStatus.contains("установлено", Qt::CaseInsensitive)) {
        item->setBackground(QColor(218, 252, 175)); //салатовый для установленного подключения
    } else {
        item->setBackground(QColor(255, 255, 255)); //белый фон для других состояний
    }
}

void MainWindow::printModbusData() const
{
    for (auto it = modbusDataMap.begin(); it != modbusDataMap.end(); ++it) {
        qDebug() << "Key:" << it.key()
                 << "IP:" << it.value().ip
                 << "ModuleType:" << it.value().moduleType
                 << "Address:" << it.value().address
                 << "Value:" << it.value().value;
    }
}

void MainWindow::storeReadValue(const QString &ip, const QString &moduleType, int address, quint16 value)
{
    QString key = QString("%1_%2").arg(ip).arg(moduleType);
    readValueStorage[key][address] = value;

    //проверяем, отличается ли значение от предыдущего
    bool changed = false;
    if (!previousValues.contains(key) || !previousValues[key].contains(address)) {
        previousValues[key][address] = 0; // инициализируем, если не было
    }

    quint16 prevVal = previousValues[key][address];
    if (value != prevVal) {
        changed = true;
        qDebug()<<address<<key<<prevVal<<"PREVIOUS"<<value;
    }

    if (changed) {
        qDebug() << "Изменено значение для" << ip << moduleType << address << "с" << prevVal << "на" << value;
        updateTableValue(ip, moduleType, address, value);
        if (currentMode == AlgorithmMode) {
            for (int bitIndex = 0; bitIndex < 16; ++bitIndex) {
                if ((prevVal ^ value) & (1 << bitIndex)) {
                    //бит изменился
                    bool currBitSet = (value & (1 << bitIndex)) != 0;
                    QString fullAddress = QString("%1.%2").arg(QString::number(address)).arg(bitIndex);
                    QString source = uniqueIPsWithSources.value(ip);

                    if (currBitSet) {                        
                        logMessage("[ALGO] Срабатывает алгоритм для бита: " + QString::number(bitIndex));
                        qDebug() << "[ALGO] Срабатывает алгоритм для бита:" << bitIndex;
                        processAlgorithmData(source, moduleType, fullAddress, 1); // отправляем 1, если бит установлен
                    } else {
                        processAlgorithmData(source, moduleType, fullAddress, 0); // можно и 0, если нужно
                    }
                }
            }
        }
        previousValues[key][address] = value;
    }
}

void MainWindow::updateTableValue(const QString &ip, const QString &moduleType, int address, quint16 value)
{
    if (moduleType == "AI") {
        QString key = makeKeyAI(ip, address);
        const auto rows = rowIndexMap.value(key);
        for (int row : rows) {
            model->setData(model->index(row, 9), value, Qt::EditRole);
        }
        return;
    }
    if (moduleType == "DI") {
        //проходим по всем 16 возможным битам, обновим только существующие строки
        for (int bit = 0; bit < 16; ++bit) {
            bool bitValue = (value & (1 << bit)) != 0;
            QString key = makeKeyDI(ip, address, bit);
            const auto rows = rowIndexMap.value(key);
            for (int row : rows) {
                model->setData(model->index(row, 9), bitValue ? 1 : 0, Qt::EditRole);
            }
        }
        return;
    }
}

void MainWindow::updateAlgorythmValue(const QString &ip, const QString &moduleType, int address, quint16 value)
{
    if (moduleType == "AO") {
        QString key = makeKeyAO(ip, address);
        const auto rows = rowIndexMap.value(key);
        for (int row : rows) {
            model->setData(model->index(row, 9), value, Qt::EditRole);
        }
        return;
    }
    if (moduleType == "DO") {
        for (int bit = 0; bit < 16; ++bit) {
            bool bitValue = (value & (1 << bit)) != 0;
            QString key = makeKeyDO(ip, address, bit);
            const auto rows = rowIndexMap.value(key);
            for (int row : rows) {
                model->setData(model->index(row, 9), bitValue ? 1 : 0, Qt::EditRole);
            }
        }
        return;
    }
}

void MainWindow::buildRowIndex()
{
    rowIndexMap.clear();
    for (int row = 0; row < model->rowCount(); ++row) {
        QString ip = model->index(row, 2).data().toString();
        QString moduleType = model->index(row, 7).data().toString();
        QString addressStr = model->index(row, 8).data().toString();
        if (ip.isEmpty() || moduleType.isEmpty() || addressStr.isEmpty()) continue;
        if (moduleType == "AI" || moduleType == "AO") {
            bool ok = false;
            int address = addressStr.toInt(&ok);
            if (!ok) continue;
            QString key = (moduleType == "AI") ? makeKeyAI(ip, address) : makeKeyAO(ip, address);
            rowIndexMap[key].append(row);
        } else if (moduleType == "DI" || moduleType == "DO") {
            QStringList parts = addressStr.split(".");
            if (parts.size() < 2) continue;
            int base = parts[0].toInt();
            int bit = parts[1].toInt();
            QString key = (moduleType == "DI") ? makeKeyDI(ip, base, bit) : makeKeyDO(ip, base, bit);
            rowIndexMap[key].append(row);
        }
    }
}

int retryCount = 3;
void MainWindow::sendSingleRequest(const QString &ip, const QString &moduleType, int address, quint16 value)
{
    qDebug() << "Отправляем запрос для IP:" << ip << ", Тип модуля:" << moduleType;
    qDebug() << "Адрес регистра:" << address << ", Значение:" << value;

    //отправляем через имеющийся worker (без перемещения клиента в UI-поток)
    ModbusWorker *worker = modbusWorkers.value(ip, nullptr);
    if (!worker) {
        logMessage(QString("Ошибка: Нет worker для IP: %1").arg(ip));
        addToRetryQueue(ip, address, value);
        return;
    }
    QModbusTcpClient *client = worker->getClient();
    if (!client || client->state() != QModbusDevice::ConnectedState) {
        logMessage(QString("Клиент не подключен для IP: %1").arg(ip));
        addToRetryQueue(ip, address, value);
        return;
    }

    //формируем пакет
    WriteBatch batch;
    batch.startAddress = address;
    batch.values.append(value);

    //добавляем пакет в очередь
    addToWriteQueue(ip, batch);

    //логируем успешное добавление в очередь
    qDebug() << "Запрос успешно добавлен в очередь для IP:" << ip << ", Адрес:" << address << ", Значение:" << value;
}

void MainWindow::addToRetryQueue(const QString &ip, int address, quint16 value)
{
    //схлопывание retry: если адрес уже есть — обновим значение, иначе добавим
    auto &tasks = retryQueue[ip];
    bool updated = false;
    for (int i = 0; i < tasks.size(); ++i) {
        if (tasks[i].first == address) {
            tasks[i].second = value;
            updated = true;
            break;
        }
    }
    if (!updated) {
        tasks.append(qMakePair(address, value));
    }
    logMessage("Добавлено в очередь повторных попыток: IP: " + ip + ", Адрес: " + QString::number(address) + ", Значение: " + QString::number(value));
    qDebug() << "Добавлено в очередь повторных попыток: IP:" << ip << ", Адрес:" << address << ", Значение:" << value;
}

void MainWindow::processRetryQueue()
{
    for (auto it = retryQueue.begin(); it != retryQueue.end(); ++it) {
        QString ip = it.key();
        QList<QPair<int, quint16>> tasks = it.value();

        for (const auto &task : tasks) {
            int address = task.first;
            quint16 value = task.second;
            qDebug() << "Повторная попытка записи из очереди: IP:" << ip << ", Адрес:" << address << ", Значение:" << value;
            logMessage("Повторная попытка записи из очереди: IP: " + ip + ", Адрес: " + QString::number(address) + ", Значение: " + QString::number(value));
            sendSingleRequest(ip, "", address, value); //повторная отправка
        }

        retryQueue[ip].clear(); //очищаем очередь после обработки
    }
}

void MainWindow::addToWriteQueue(const QString &ip, const WriteBatch &batch)
{
    //получаем worker для данного IP
    if (!modbusWorkers.contains(ip)) {
        logMessage("Нет клиента для записи на IP: " + ip);
        qWarning() << "Нет клиента для записи на IP:" << ip;
        return;
    }
    ModbusWorker *worker = modbusWorkers[ip];
    QModbusTcpClient *client = worker->getClient(); 
	
    if (!client || client->state() != QModbusDevice::ConnectedState) {
        QString ipFromMap = client ? client->connectionParameter(QModbusDevice::NetworkAddressParameter).toString() : "Unknown";
        logMessage("Клиент не подключен или недействителен для IP: "+ipFromMap);
        qWarning() << "Клиент не подключен или недействителен для IP:" << ip;
        return;
    }
    writeQueue[ip].append(batch);
    QMetaObject::invokeMethod(worker, "writeValue", Qt::QueuedConnection,
                              Q_ARG(int, batch.startAddress),
                              Q_ARG(quint16, batch.values.first()));
}
/*
void MainWindow::sendAllToModbus()
{
    init = true;
    qDebug() << "Начинаем отправку всех значений DO/AO в Modbus...";
    infoLabel->setText("Инфо: Подождите, данные инициализируются..");
    readStatusLabel->setText("Производится отправка значений и чтение из Modbus..");
    writeStatusLabel->setText("Производится отправка значений и чтение из Modbus..");
    startReadingFromModbus();
    for (auto it = valueStorage.begin(); it != valueStorage.end(); ++it) {
        QString key = it.key();
        QStringList parts = key.split("_");
        if (parts.size() < 2) continue;

        QString ip = parts[0];
        QString moduleType = parts[1];

        //проверяем, что тип модуля - DO или AO
        if (moduleType != "DO" && moduleType != "AO") continue;

        QMap<int, quint16> registers = it.value();

        for (auto regIt = registers.begin(); regIt != registers.end(); ++regIt) {
            int address = regIt.key();
            quint16 value = regIt.value();
            //отправляем значение в Modbus
            sendSingleRequest(ip, moduleType, address, value);
        }
    }
    qDebug() << "Отправка завершена.";
}
*/
void MainWindow::loadAlgorithmData()
{
    //создаем модель для листа "Результат"
    ExcelModel resultModel;
    if (!resultModel.loadResultsData("UIP_PLC.xlsx", "Результат")) {
        qWarning() << "Ошибка при загрузке данных из листа 'Результат'.";
        return;
    }

    //инициализируем хранилище Algorythm
    algorythmStorage.clear();

    //проходим по всем строкам модели
    for (int row = 0; row < resultModel.rowCount(); ++row) {
        QString source = resultModel.index(row, 0).data().toString();       // Ист. ОУ (выш)
        QString moduleType = resultModel.index(row, 1).data().toString();   // Тип модуля
        QString address = resultModel.index(row, 2).data().toString();      // Адрес
        QString sourceSignal = resultModel.index(row, 3).data().toString(); // Цель ОУ (выш)
        QString outputDescription = resultModel.index(row, 4).data().toString(); // Ц. опис. Вывода

        QString sourceO = resultModel.index(row, 5).data().toString();      // Ист. ОУ (выш) O
        QString moduleTypeO = resultModel.index(row, 6).data().toString();  // Тип модуля O
        QString addressO = resultModel.index(row, 7).data().toString();     // Адрес O
        QString sourceSignalO = resultModel.index(row, 8).data().toString(); // Цель ОУ (выш)
        QString outputDescriptionO = resultModel.index(row, 9).data().toString(); // Ц. опис. Вывода O

        //формируем уникальный ключ для исходных данных
        QString key = QString("%1_%2_%3").arg(source).arg(moduleType).arg(address);
        qDebug()<<"КЛЮЧ: "<<key;
        //сохраняем связку в хранилище (несколько выходов на один вход допускаются)
        algorythmStorage.insert(key, {
                                     source,
                                     moduleType,
                                     address,
                                     sourceSignal,
                                     outputDescription,
                                     sourceO,
                                     moduleTypeO,
                                     addressO,
                                     sourceSignalO,
                                     outputDescriptionO
                                 });
    }
    algorithmDelays["Пуск"] = 2000;   // 2 секунды
    algorithmDelays["Стоп"] = 2000;
    algorithmDelays["Открыть"] = 3000; // 3 секунды
    algorithmDelays["Закрыть"] = 3000;

    qDebug() << "Загружено записей для алгоритма:" << algorythmStorage.size();
}

void MainWindow::processAlgorithmData(const QString &source, const QString &moduleType, const QString &address, quint16 value)
{
    if (source.isEmpty()) {
        qWarning() << "[Алгоритм] Источник пустой. Невозможно обработать алгоритм.";
        return;
    }

    //формируем ключ, как и в loadAlgorithmData()
    //QString src = uniqueIPsWithSources[source]; //это если передается IP
    QString key = QString("%1_%2_%3").arg(source).arg(moduleType).arg(address);
    qDebug() << key << "ключ поиска";
    logMessage(key+" ключ поиска");

    if (!algorythmStorage.contains(key)) {
        qDebug() << "Нет совпадений для ключа" << key;
        return;
    }

    //для одного входного сигнала (DI/AI) может быть несколько выходов (несколько строк в "Результат"), обрабатываем их все
    const auto entries = algorythmStorage.values(key);

    writeStatusLabel->setText("Ожидание ответного изменения значений (c задержкой delta)...");

    for (const AlgorythmData &data : entries) {
        qDebug() << "[ALGO] Найдена строка для ключа" << key
                 << "sourceO:" << data.sourceO
                 << "moduleTypeO:" << data.moduleTypeO
                 << "addressO:" << data.addressO
                 << "outputDescription:" << data.outputDescription
                 << "outputDescriptionO:" << data.outputDescriptionO;

        processOutputDescription(data, value);
    }

}
//содержимое - как реагировать на открыть/закрыть, пуск/стоп и вперед/назад
void MainWindow::processOutputDescription(const AlgorythmData &data, quint16 bitValue)
{
    // Реагируем только на фронт 0 -> 1 для всех сигналов (Пуск, Стоп, Вперед, Назад, Открыть, Закрыть)
    if (bitValue != 1) {
        qDebug() << "Значение не изменилось с 0 на 1 (для" << data.outputDescription << "). Пропускаем обработку.";
        logMessage("Значение не изменилось с 0 на 1. Пропускаем обработку.");
        return;
    }

       QStringList outputParts = data.addressO.split(".");
       if (outputParts.size() < 2) {
           qWarning() << "[Алгоритм] Адрес выхода некорректный:" << data.addressO;
           return;
       }

       int baseAddressO = outputParts[0].toInt();
       int bitIndexO = outputParts[1].toInt();

       QStringList inputParts = data.address.split(".");
       if (inputParts.size() < 2) {
           qWarning() << "[Алгоритм] Адрес входа некорректный:" << data.address;
           return;
       }

       int baseAddress = inputParts[0].toInt();
       int bitIndex = inputParts[1].toInt();

       QString sourceIp = sourceToIpMap[data.sourceO];
       QString keyO = QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO);

       if (!valueStorage.contains(keyO) || !valueStorage[keyO].contains(baseAddressO)) {
           qWarning() << "[Алгоритм] Адрес O не найден в valueStorage";
           return;
       }

       if (data.outputDescription.contains("Пуск", Qt::CaseInsensitive)) {
           inAlgorithmStatus(data, baseAddress, bitIndex);
           auto action = [this, data, sourceIp, baseAddressO, bitIndexO]() {
               quint16 currentValue = valueStorage[QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO)][baseAddressO];
               quint16 newValue = currentValue | (1 << bitIndexO); // устанавливаем бит

               handleAlgorithmResult(sourceIp, data.moduleTypeO, baseAddressO, newValue);
               loadAlgorithmStatus(data, baseAddressO, bitIndexO, newValue);

               //обновляем AO: DO 0 -> 1 = "Работа началась"
               applyAOAlgorithm(data.sourceO, baseAddressO, bitIndexO, true);
           };

           pauseSignal(2000, "Пуск", action);
       }
       else if (data.outputDescription.contains("Стоп", Qt::CaseInsensitive)) {
           inAlgorithmStatus(data, baseAddress, bitIndex);
           auto action = [this, data, sourceIp, baseAddressO, bitIndexO]() {
               quint16 currentValue = valueStorage[QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO)][baseAddressO];
               quint16 newValue = currentValue & ~(1 << bitIndexO); // сбрасываем бит

               handleAlgorithmResult(sourceIp, data.moduleTypeO, baseAddressO, newValue);
               loadAlgorithmStatus(data, baseAddressO, bitIndexO, newValue);

               //обновляем общий статус "Работа датчика"
               setWorkSignal(data.sourceO, data.addressO, true);

               //обновляем AO: DO 1 -> 0 = "Работа закончилась"
               applyAOAlgorithm(data.sourceO, baseAddressO, bitIndexO, false);
           };

           pauseSignal(2000, "Стоп", action);
       }
       else if (data.outputDescription.contains("Открыть", Qt::CaseInsensitive)) {
           inAlgorithmStatus(data, baseAddress, bitIndex);
           auto action = [this, data, sourceIp, baseAddressO, bitIndexO]() {
               QString keyO = QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO);
               quint16 currentValue = valueStorage[keyO][baseAddressO];

               quint16 newValue = currentValue | (1 << bitIndexO);

               int nextBitIndex = bitIndexO + 1;
               newValue &= ~(1 << nextBitIndex);

               handleAlgorithmResult(sourceIp, data.moduleTypeO, baseAddressO, newValue);
               loadAlgorithmStatus(data, baseAddressO, bitIndexO, newValue);
           };

           pauseSignal(3000, "Открыть", action);
       }
       else if (data.outputDescription.contains("Закрыть", Qt::CaseInsensitive)) {
           inAlgorithmStatus(data, baseAddress, bitIndex);
           auto action = [this, data, sourceIp, baseAddressO, bitIndexO]() {
               QString keyO = QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO);
               quint16 currentValue = valueStorage[keyO][baseAddressO];

               quint16 newValue = currentValue | (1 << bitIndexO);

               int prevBitIndex = bitIndexO - 1;
               newValue &= ~(1 << prevBitIndex);

               handleAlgorithmResult(sourceIp, data.moduleTypeO, baseAddressO, newValue);
               loadAlgorithmStatus(data, baseAddressO, bitIndexO, newValue);
           };

           pauseSignal(3000, "Закрыть", action);
       }
       else if (data.outputDescription.contains("Вперед", Qt::CaseInsensitive)) {
           if (data.outputDescriptionO.contains("Работа датчика", Qt::CaseInsensitive)) {
               auto action = [this, data]{
                   //включаем "Работа датчика" (насос в работе независимо от направления)
                   setWorkSignal(data.sourceO, data.addressO, false);
               };
               pauseSignal(3000, "Работа датчика", action);
               return;
           }
           inAlgorithmStatus(data, baseAddress, bitIndex);
           auto action = [this, data, sourceIp, baseAddressO, bitIndexO]() {
               QString keyO = QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO);
               qDebug() << "!!!key O (Вперед):" << keyO;

               //текущее значение регистра выхода
               quint16 currentValue = valueStorage[keyO][baseAddressO];

               //устанавливаем "Вперед"
               quint16 newValue = currentValue | (1 << bitIndexO);

               //для насоса считаем, что "Назад" — соседний бит (bitIndexO + 1)
               int reverseBitIndex = bitIndexO + 1;
               newValue &= ~(1 << reverseBitIndex);

               qDebug() << "!!!Вперед new:" << newValue;
               handleAlgorithmResult(sourceIp, data.moduleTypeO, baseAddressO, newValue);
               loadAlgorithmStatus(data, baseAddressO, bitIndexO, newValue);
           };

           pauseSignal(2000, "Вперед", action);
       }
       else if (data.outputDescription.contains("Назад", Qt::CaseInsensitive)) {
           if (data.outputDescriptionO.contains("Работа датчика", Qt::CaseInsensitive)) {
               auto action = [this, data]{
                   //включаем "Работа датчика" (насос в работе независимо от направления)
                   setWorkSignal(data.sourceO, data.addressO, false);
               };
               pauseSignal(3000, "Работа датчика", action);
               return;
           }
           inAlgorithmStatus(data, baseAddress, bitIndex);
           auto action = [this, data, sourceIp, baseAddressO, bitIndexO]() {
               QString keyO = QString("%1_%2").arg(sourceIp).arg(data.moduleTypeO);
               qDebug() << "!!!key O (Назад):" << keyO;

               //текущее значение регистра выхода
               quint16 currentValue = valueStorage[keyO][baseAddressO];

               //устанавливаем "Назад"
               quint16 newValue = currentValue | (1 << bitIndexO);

               //для насоса считаем, что "Вперед" — соседний бит (bitIndexO - 1)
               int forwardBitIndex = bitIndexO - 1;
               if (forwardBitIndex >= 0) {
                   newValue &= ~(1 << forwardBitIndex);
               }

               handleAlgorithmResult(sourceIp, data.moduleTypeO, baseAddressO, newValue);
               loadAlgorithmStatus(data, baseAddressO, bitIndexO, newValue);
           };

           pauseSignal(2000, "Назад", action);
       }
}

//заготовка для отправки DO скопом
quint16 MainWindow::assembleWordFromBits(const QString &ip, const QString &moduleType, int baseAddress)
{
    quint16 word = 0;

    for (int row = 0; row < model->rowCount(); ++row) {
        QString currentIp = model->index(row, 2).data().toString();
        QString currentModuleType = model->index(row, 7).data().toString();
        QString addressStr = model->index(row, 8).data().toString();

        QStringList parts = addressStr.split(".");
        if (parts.size() < 2) continue;

        int currentBase = parts[0].toInt();
        int currentBit = parts[1].toInt();

        if (currentIp == ip && currentModuleType == moduleType && currentBase == baseAddress) {
            bool isSet = model->index(row, 9).data(Qt::EditRole).toBool();
            if (isSet) {
                word |= (1 << currentBit);
            } else {
                word &= ~(1 << currentBit); //явно сбрасываем
            }
        }
    }
    return word;
}

void MainWindow::setWorkSignal(const QString &targetSource, const QString &targetAddress, bool on)
{
    for (const AlgorythmData &d : algorythmStorage.values()) {
        //ищем по источнику DO и описанию, с привязкой к адресу выхода для точного совпадения
        if (d.sourceO == targetSource &&
                d.addressO == targetAddress &&
                d.outputDescriptionO.toLower().contains("работа датчика")) {

            QStringList addrParts = d.addressO.split(".");
            if (addrParts.size() < 2) continue;

            int baseAddr = addrParts[0].toInt();
            int bitIdx = addrParts[1].toInt();

            QString sensorIp = sourceToIpMap.value(d.sourceO);
            if (sensorIp.isEmpty()) {
                qWarning() << "[setWorkSignal] Не найден IP для источника датчика" << d.sourceO;
                continue;
            }
            QString storageKey = QString("%1_%2").arg(sensorIp).arg(d.moduleTypeO);
            if (!valueStorage.contains(storageKey) || !valueStorage[storageKey].contains(baseAddr)) continue;

            quint16 currentValue = valueStorage[storageKey][baseAddr];

            //меняем только нужный бит
            quint16 newValue = on ? (currentValue | (1 << bitIdx))
                                  : (currentValue & ~(1 << bitIdx));

            //обновляем valueStorage сразу, до отправки в Modbus
            valueStorage[storageKey][baseAddr] = newValue;

            qDebug() << "[setWorkSignal] Работа датчика" << d.sourceO << "IP" << sensorIp
                     << "addr" << baseAddr << "bit" << bitIdx
                     << "on?" << on << "old" << currentValue << "new" << newValue;

            handleAlgorithmResult(sensorIp, d.moduleTypeO, baseAddr, newValue);

            if (writeStatusLabel) {
                QString addrWithBit = QString("%1.%2").arg(baseAddr).arg(bitIdx);
                QString sensorText = QString("Работа датчика %1 по адресу %2 (прибор %3) -> %4")
                                     .arg(d.sourceSignalO.isEmpty() ? d.outputDescriptionO : d.sourceSignalO)
                                     .arg(addrWithBit)
                                     .arg(d.sourceO)
                                     .arg(on ? "1" : "0");
                writeStatusLabel->setText(sensorText);
            }
            return; //достаточно одной строки на источник
        }
    }
}

//функция, обновляющая надпись о последнем прочитанном значении
void MainWindow::updateReadStatus(const QString &ip, const QString &moduleType, int address, quint16 value)
{
    QString key = ip + "_" + moduleType;

    //проверяем, было ли уже сохранено значение
    if (!previousValues.contains(key) || !previousValues[key].contains(address)) {
        previousValues[key][address] = value;
        return;
    }

    quint16 previousValue = previousValues[key][address];

    if (value == previousValue) {
        return; //значение не изменилось - не обновляем статус
    }

    QString source = uniqueIPsWithSources.value(ip, ip);
    bool foundValidBit = false;

    if (moduleType == "DI") {
        //ищем наибольший изменённый бит
        for (int bitIndex = 15; bitIndex >= 0; --bitIndex) {
            bool prevBit = (previousValue & (1 << bitIndex)) != 0;
            bool currBit = (value & (1 << bitIndex)) != 0;

            if (prevBit != currBit) {
                //проверяем, есть ли такая запись в модели
                for (int row = 0; row < model->rowCount(); ++row) {
                    QString currentIp = model->index(row, 2).data().toString();
                    QString currentModuleType = model->index(row, 7).data().toString();
                    QString addressStr = model->index(row, 8).data().toString();

                    QStringList parts = addressStr.split(".");
                    if (parts.size() < 2) continue;

                    int baseAddress = parts[0].toInt();
                    int bitIndexInModel = parts[1].toInt();

                    if (currentIp == ip && currentModuleType == moduleType && baseAddress == address && bitIndexInModel == bitIndex) {
                        //такой бит существует в модели => выводим его
                        readStatusLabel->setText(QString("Последнее изменённое значение DI: %1 по адресу %2.%3 (прибор %4).")
                                     .arg(currBit ? "1" : "0")
                                     .arg(address)
                                     .arg(bitIndex)
                                     .arg(source));

                        foundValidBit = true;
                        break;
                    }
                }
                if (foundValidBit) break;
            }
        }

        if (!foundValidBit) {
            //если ни один бит не найден в модели — вывести общее сообщение
            readStatusLabel->setText(QString("Последнее изменённое значение: %1 по адресу %2 (прибор %3).")
                                     .arg(value)
                                     .arg(address)
                                     .arg(source));
        }
    } else if (moduleType == "AI") {
        readStatusLabel->setText(QString("Последнее изменённое значение AI: %1 по адресу %2 (прибор %3).")
                                 .arg(value)
                                 .arg(address)
                                 .arg(source));
    }
}

//задержка срабатывания алгоритма - управляемое количество секунд и тип сигнала (пуск, стоп, открыть, закрыть)
void MainWindow::pauseSignal(int msec, const QString &signalType, std::function<void()> action)
{
    int delayMs = algorithmDelays.value(signalType, msec); //если в мапе нет — используем msec

        qDebug() << "[ALGO] Задержка" << signalType << delayMs << "мс";

        if (delayMs > 0 && action) {
            QTimer::singleShot(delayMs, this, action); //выполняем action через задержку
        } else {
            qWarning() << "[ALGO] Нулевая задержка или пустой action для" << signalType;
            if (action) {
                action(); //выполнить немедленно, если задержка == 0
            }
        }
}

void MainWindow::handleAlgorithmResult(const QString &sourceIp,
                                        const QString &moduleTypeO,
                                        int baseAddressO,
                                        quint16 newValue)
{
    QString keyO = QString("%1_%2").arg(sourceIp).arg(moduleTypeO);

    //сохраняем обновлённое значение в valueStorage
    valueStorage[keyO][baseAddressO] = newValue;

    qDebug() << "[ALGO] Запись запланирована для" << sourceIp << "по адресу" << baseAddressO << "со значением" << newValue;
    logMessage("[ALGO] Запись производится для " + sourceIp + " по адресу " + QString::number(baseAddressO) + " со значением " + QString::number(newValue));

    //обновляем таблицу
    updateAlgorythmValue(sourceIp, moduleTypeO, baseAddressO, newValue);
}

void MainWindow::inAlgorithmStatus(const AlgorythmData &data, int baseAddress, int bitIndex)
{
    //обновляем readStatusLabel
    QString displayText = QString("Сработал сигнал \"%1\" от источника %2 (адрес %3.%4) -> 1\n(прибор %5)")
                          .arg(data.outputDescription)
                          .arg(data.sourceSignal)
                          .arg(baseAddress)
                          .arg(bitIndex)
                          .arg(data.source);

    readStatusLabel->setText(displayText);
}

void MainWindow::loadAlgorithmStatus(const AlgorythmData &data, int baseAddressO, int bitIndexO, quint16 value)
{
    //обновляем writeStatusLabel
    bool currBit = (value & (1 << bitIndexO)) != 0;
    QString displayTextWrite = QString("Сработал сигнал \"%1\" от источника %2 (адрес %3.%4) -> %5\n(прибор %6)")
                          .arg(data.outputDescriptionO)
                          .arg(data.sourceSignalO)
                          .arg(baseAddressO)
                          .arg(bitIndexO)
                          .arg(currBit ? "1" : "0")
                          .arg(data.sourceO);

    writeStatusLabel->setText(displayTextWrite);
}

//обработка данных для аналогов
void MainWindow::loadAOAlgorithmData()
{
    ExcelModel resultModel;
    if (!resultModel.loadResultsData("UIP_PLC.xlsx", "Результат")) {
        qWarning() << "Не удалось загрузить данные из Excel";
        return;
    }
    for (int row = 0; row < resultModel.rowCount(); ++row) {
            //проверяем, что это AO строка
            QString moduleTypeO = resultModel.index(row, 11).data().toString(); // столбец O — Тип модуля O

            if (moduleTypeO != "AO") continue;

            QString aoSource = resultModel.index(row, 10).data().toString(); // N — Цель ОУ (выш)
            QString aoAddressStr = resultModel.index(row, 12).data().toString(); // M — Адрес
            QString aoTag = resultModel.index(row, 13).data().toString(); // I — Ц. опис. вывода (P3001)

            bool ok;
            int aoAddress = aoAddressStr.toInt(&ok);
            if (!ok || aoSource.isEmpty() || aoTag.isEmpty()) {
                qDebug() << "Пропущена строка:" << row << "aoAddressStr:" << aoAddressStr << "aoSource:" << aoSource << "aoTag:" << aoTag;
                continue;
            }

            // Ищем связанный DO
            QString doSource = resultModel.index(row, 5).data().toString(); // K — Ист. ОУ (выш)
            QString doAddressStr = resultModel.index(row, 7).data().toString(); // M — Адрес (общий)
            double k1 = resultModel.index(row, 14).data().toDouble(); // P — K1
            double k2 = resultModel.index(row, 15).data().toDouble(); // Q — K2
            double minValue = resultModel.index(row, 16).data().toDouble(); // R — Min
            double maxValue = resultModel.index(row, 17).data().toDouble(); // S — Max

            QStringList doParts = doAddressStr.split(".");
            if (doParts.size() < 2) {
                qDebug() << "Некорректный адрес DO:" << doAddressStr;
                continue;
            }

            int doBase = doParts[0].toInt();
            int doBit = doParts[1].toInt();

            AOAlgorythmData data;
            data.doSource = doSource;
            data.doBaseAddress = doBase;
            data.doBitIndex = doBit;            
            data.doValue = 0; //будет обновляться

            data.aoSource = aoSource;
            data.aoAddress = aoAddress;
            data.aoTag = aoTag;
            data.k1 = k1;
            data.k2 = k2;
            data.minValue = minValue;
            data.maxValue = maxValue;

            data.aoValue = 0; //будет обновляться
            aoAlgorithms.append(data);
            qDebug() << "[AOAlgo] Загружена связка:" << data.doSource << data.doBaseAddress << "." << data.doBitIndex
                     << data.doValue << "->" << data.aoSource << data.aoAddress << data.aoTag << "K1:" << k1 << "K2:" << k2
                     << "minValue: " << data.minValue << "minValue: " << data.maxValue <<  "Value: " <<data.aoValue;
        }

        qDebug() << "[AOAlgorithms] Загружено связок DO->AO:" << aoAlgorithms.size();
}

void MainWindow::applyAOAlgorithm(const QString &doSource, int doBaseAddress, int doBitIndex, bool isWorkStarted)
{
    qDebug() << "[applyAOAlgorithm] Вызов для DO:" << doSource << doBaseAddress << doBitIndex << "isWorkStarted:" << isWorkStarted;

    for (const AOAlgorythmData &algo : qAsConst(aoAlgorithms)) {
        if (algo.doSource == doSource && algo.doBaseAddress == doBaseAddress && algo.doBitIndex == doBitIndex) {
            QString tag = algo.aoTag.trimmed().toUpper();
            QString timerKey = QString("%1_%2_%3").arg(algo.doSource).arg(algo.doBaseAddress).arg(algo.doBitIndex);

            //всегда останавливаем текущий процесс
            stopTimerAndCleanup(timerKey);
            if (isWorkStarted) {
                if (tag.startsWith("Р") || tag.startsWith("P")) {
                    startAORampIncrease(algo);
                } else if (tag.startsWith("Н") || tag.startsWith("H")) {
                    startAORampDecrease(algo);
                }
            } else {
                handleAORampStop(algo);
            }
            return;
        }
    }

    qWarning() << "[applyAOAlgorithm] Связка не найдена для DO:" << doSource << doBaseAddress << doBitIndex;
}

void MainWindow::handleAOAlgorithm(const AOAlgorythmData &algo, bool isWorkStarted)
{
    QString aoIp = sourceToIpMap[algo.aoSource];
    if (aoIp.isEmpty()) {
        qWarning() << "[handleAOAlgorithm] Не найден IP для AO источника:" << algo.aoSource;
        return;
    }

    QString key = QString("%1_AO").arg(aoIp);
    if (!valueStorage.contains(key) || !valueStorage[key].contains(algo.aoAddress)) {
        qWarning() << "[handleAOAlgorithm] AO адрес не найден:" << algo.aoAddress;
        return;
    }

    quint16 currentValue = valueStorage[key][algo.aoAddress];
    quint16 newValue = currentValue;

    if (isWorkStarted) {
        // Работа началась -> увеличиваем на K1
        newValue = currentValue + static_cast<int>(algo.k1);
        qDebug() << "[ALGO] Работа началась -> AO_" << algo.aoAddress << "+=" << algo.k1;
    } else {
        //работа закончилась
        if (algo.aoTag.startsWith("P", Qt::CaseInsensitive) || algo.aoTag.startsWith("Р", Qt::CaseInsensitive)) { //неочевидно, там русские или английские
            // Уменьшаем до K2
            newValue = static_cast<int>(algo.k2);
            qDebug() << "[ALGO] Работа закончилась -> AO_" << algo.aoAddress << "= K2 =" << algo.k2;
        } else if (algo.aoTag.startsWith("H", Qt::CaseInsensitive) || algo.aoTag.startsWith("Н", Qt::CaseInsensitive)) { //неочевидно, там русские или английские
            //ничего не делаем
            qDebug() << "[ALGO] Работа закончилась, но AO начинается с H — значение не меняем";
            return;
        }
    }

    //ограничиваем диапазон
    if (newValue >= static_cast<quint16>(algo.maxValue)) {
        newValue = static_cast<quint16>(algo.maxValue);
    }
    //не ниже minValue
    if (newValue <= static_cast<quint16>(algo.minValue)) {
        newValue = static_cast<quint16>(algo.minValue);
    }

    //обновляем хранилище и отправляем
    valueStorage[key][algo.aoAddress] = newValue;
    updateAlgorythmValue(aoIp, "AO", algo.aoAddress, newValue);

    WriteBatch batch;
    batch.startAddress = algo.aoAddress;
    batch.values.append(newValue);
    addToWriteQueue(aoIp, batch);

    //лог
    QString message = QString("%1 обновлено: %2 -> %3 (значение: %4)")
                      .arg(algo.aoSource)
                        .arg(algo.aoTag)
                      .arg(algo.aoAddress)
                      .arg(newValue);
    logMessage(message);
}

void MainWindow::startAORampIncrease(const AOAlgorythmData &algo)
{
    QPointer<MainWindow> self = this;
    QString timerKey = QString("%1_%2_%3").arg(algo.doSource).arg(algo.doBaseAddress).arg(algo.doBitIndex);
        qDebug() << "[startAORampIncrease] Запуск для:" << timerKey
                 << "aoSource:" << algo.aoSource
                 << "k1:" << algo.k1
                 << "maxValue:" << algo.maxValue;

        QString aoIp = sourceToIpMap.value(algo.aoSource.trimmed(), "");
        if (aoIp.isEmpty()) {
            qWarning() << "[startAORampIncrease] Не найден IP для aoSource:" << algo.aoSource;
            return;
        }

        QString key = QString("%1_AO").arg(aoIp);
        if (!valueStorage.contains(key)) {
            qWarning() << "[startAORampIncrease] Нет данных в valueStorage для ключа:" << key;
            return;
        }
        if (!valueStorage[key].contains(algo.aoAddress)) {
            qWarning() << "[startAORampIncrease] Адрес" << algo.aoAddress << "не найден в" << key;
            return;
        }

        QTimer *timer = new QTimer(this);
        timer->setInterval(1000);
        timer->setSingleShot(false);

        connect(timer, &QTimer::timeout, this, [this, self, algo, timerKey, timer, aoIp, key]() {
            if (!self) {
                qWarning() << "[startAORampIncrease] this == nullptr!";
                timer->stop();
                timer->deleteLater();
                return;
            }

            if (!valueStorage.contains(key) || !valueStorage[key].contains(algo.aoAddress)) {
                qWarning() << "[startAORampIncrease] Данные исчезли";
                timer->stop();
                timer->deleteLater();
                return;
            }

            quint16 currentValue = valueStorage[key][algo.aoAddress];
            quint16 newValue = currentValue + static_cast<int>(algo.k1);

            if (newValue >= static_cast<quint16>(algo.maxValue)) {
                newValue = static_cast<quint16>(algo.maxValue);
                updateAOValue(aoIp, algo.aoAddress, newValue, "AO достиг максимума");

                timer->stop();
                timer->deleteLater();
                if (aoRampTimers.contains(timerKey)) {
                    aoRampTimers.remove(timerKey);
                }
            } else {
                updateAOValue(aoIp, algo.aoAddress, newValue, "Увеличение AO");
            }
        });

        timer->start();
        aoRampTimers[timerKey] = timer; //перезаписываем
}

void MainWindow::startAORampDecrease(const AOAlgorythmData &algo)
{
    QString timerKey = QString("%1_%2_%3").arg(algo.doSource).arg(algo.doBaseAddress).arg(algo.doBitIndex);
    qDebug() << "Запуск уменьшения для:" << timerKey;

    QTimer *timer = new QTimer(this);
    timer->setInterval(1000);
    timer->setSingleShot(false);

    connect(timer, &QTimer::timeout, this, [this, algo, timerKey, timer]() {
        QString aoIp = sourceToIpMap[algo.aoSource];
        if (aoIp.isEmpty()) {
            timer->stop();
            timer->deleteLater();
            return;
        }

        QString key = QString("%1_AO").arg(aoIp);
        if (!valueStorage.contains(key) || !valueStorage[key].contains(algo.aoAddress)) {
            timer->stop();
            timer->deleteLater();
            if (aoRampTimers.contains(timerKey)) {
                aoRampTimers.remove(timerKey);
            }
            return;
        }

        quint16 currentValue = valueStorage[key][algo.aoAddress];
        quint16 newValue = (currentValue >= static_cast<int>(algo.k1))
                           ? currentValue - static_cast<int>(algo.k1)
                           : 0;

        if (newValue <= static_cast<quint16>(algo.minValue)) {
            newValue = static_cast<quint16>(algo.minValue);
            updateAOValue(aoIp, algo.aoAddress, newValue, "AO достиг минимума");
            timer->stop();
            timer->deleteLater();
            if (aoRampTimers.contains(timerKey)) {
                aoRampTimers.remove(timerKey);
            }
        } else {
            updateAOValue(aoIp, algo.aoAddress, newValue, "Уменьшение AO");
        }
    });

    timer->start();
    aoRampTimers[timerKey] = timer; //перезапишет, если был
}

void MainWindow::stopTimerAndCleanup(const QString &timerKey)
{
    if (aoRampTimers.contains(timerKey)) {
        QTimer *timer = aoRampTimers[timerKey];
        timer->stop();
        timer->deleteLater();
        aoRampTimers.remove(timerKey);
        qDebug() << "[Timer] Удалён таймер:" << timerKey;
    } else {
        qDebug() << "[Timer] Таймер уже удалён или не существует:" << timerKey;
    }
}

void MainWindow::handleAORampStop(const AOAlgorythmData &algo)
{
    QString tag = algo.aoTag.trimmed().toUpper();

    //сразу выходим для H...
    if (tag.startsWith("Н") || tag.startsWith("H")) {
        qDebug() << "[AORamp] Остановка для H... — ничего не делаем";
        return;
    }

    //только для P... продолжаем
    QString aoIp = sourceToIpMap[algo.aoSource];
    if (aoIp.isEmpty()) return;

    QString key = QString("%1_AO").arg(aoIp);
    if (!valueStorage.contains(key) || !valueStorage[key].contains(algo.aoAddress)) return;

    quint16 currentValue = valueStorage[key][algo.aoAddress];
    quint16 targetValue = static_cast<quint16>(algo.k2);

    if (currentValue <= targetValue) {
        qDebug() << "[AORamp] AO_" << algo.aoAddress << "уже ≤ K2 — снижение не требуется";
        return;
    }

    QString timerKey = QString("%1_%2_%3").arg(algo.doSource).arg(algo.doBaseAddress).arg(algo.doBitIndex);

    //запускаем снижение
    QTimer *decelTimer = new QTimer(this);
    decelTimer->setInterval(1000);
    decelTimer->setSingleShot(false);

    int step = static_cast<int>(algo.k1); //берем из самого объекта!
    connect(decelTimer, &QTimer::timeout, this, [this, aoIp, key, aoAddress = algo.aoAddress, targetValue, decelTimer, timerKey, step]() mutable {
        if (!valueStorage.contains(key) || !valueStorage[key].contains(aoAddress)) {
            decelTimer->stop();
            decelTimer->deleteLater();
            return;
        }

        quint16 currentValue = valueStorage[key][aoAddress];
        quint16 newValue = (currentValue >= step) ? currentValue - step : 0;

        if (newValue < targetValue) {
            newValue = targetValue;
        }

        if (newValue != currentValue) {
            updateAOValue(aoIp, aoAddress, newValue, "Снижение AO");
        }

        if (newValue <= targetValue) {
            qDebug() << "[AORamp] AO_" << aoAddress << "достиг K2 =" << targetValue;
            //удаляем из мапы!
            if (aoRampTimers.contains(timerKey)) {
                aoRampTimers.remove(timerKey);
            }

            decelTimer->stop();
            decelTimer->deleteLater();
        }
    });

    decelTimer->start();
    aoRampTimers[timerKey] = decelTimer;
}

void MainWindow::updateAOValue(const QString &aoIp, int aoAddress, quint16 value, const QString &event)
{

    QPointer<MainWindow> self = this;
    if (!self) return;
    QString key = QString("%1_AO").arg(aoIp);
    valueStorage[key][aoAddress] = value;
    updateAlgorythmValue(aoIp, "AO", aoAddress, value);

    WriteBatch batch;
    batch.startAddress = aoAddress;
    batch.values.append(value);
    addToWriteQueue(aoIp, batch);

    QString source = uniqueIPsWithSources.value(aoIp, aoIp);

    //writeStatusLabel->setText(QString("AO %1: %2 -> %3").arg(aoAddress).arg(event).arg(value));

    //формирование единого стиль сообщения
    QString displayTextWrite = QString("Сработал сигнал \"%1\" от источника %2 (адрес %3) -> %4\n")
                          .arg(event)                    // например, "Увеличение AO"
                          .arg(source)                // кто изменился: 510ТМ6-2-3
                          .arg(aoAddress)               // адрес AO
                          .arg(value);                   // новое значение

    writeStatusLabel->setText(displayTextWrite);

    //добавление в logList
    QListWidgetItem *item = new QListWidgetItem(displayTextWrite);
    item->setForeground(Qt::darkBlue);
    logList->addItem(item);
    logList->scrollToBottom();
}

AOAlgorythmData MainWindow::findAOAlgorithmByTimerKey(const QString &timerKey) const
{
    QStringList parts = timerKey.split("_");
    if (parts.size() < 3) {
        qWarning() << "[findAOAlgorithmByTimerKey] Неверный формат ключа:" << timerKey;
        return {};
    }

    QString doSource = parts[0];
    int doBase = parts[1].toInt();
    int doBit = parts[2].toInt();

    qDebug() << "[findAOAlgorithmByTimerKey] Поиск по:" << doSource << doBase << doBit;

    for (const auto &algo : aoAlgorithms) {
        if (algo.doSource == doSource && algo.doBaseAddress == doBase && algo.doBitIndex == doBit) {
            qDebug() << "[findAOAlgorithmByTimerKey] Найдено:" << algo.aoAddress << "K2 =" << algo.k2;
            return algo;
        }
    }

    qWarning() << "[findAOAlgorithmByTimerKey] Связка не найдена для:" << timerKey;
    return {};
}

AOAlgorythmData MainWindow::findAOAlgorithmByAddress(const QString &aoIp, int aoAddress) const
{
    QString source = uniqueIPsWithSources.value(aoIp, "");
    for (const auto &algo : aoAlgorithms) {
        if (algo.aoSource == source && algo.aoAddress == aoAddress) {
            return algo;
        }
    }
    return {};
}

void MainWindow::loadInitValuesData()
{
    //загружаем лист "Значения"
    if (!valuesModel.loadResultsData("UIP_PLC.xlsx", "Значения")) {
        qWarning() << "Ошибка при загрузке данных из листа 'Значения'.";
        return;
    }

    qDebug() << "Загружено начальных значений:" << valuesModel.rowCount();
}

void MainWindow::checkDeviceInitStatusAndProceed(bool setMode)
{
    QStringList readyDevices;
    QStringList notReadyDevices;

    //проходим по всем строкам "Значения"
    for (int row = 0; row < valuesModel.rowCount(); ++row) {
        QString source = valuesModel.index(row, 0).data().toString();
        QString ip = sourceToIpMap.value(source);
        if (ip.isEmpty()) continue;

        if (m_deviceInitialized.contains(ip) && m_deviceInitialized[ip]) {
            if (!readyDevices.contains(ip)) {
                readyDevices << ip;
            }
        } else {
            if (!notReadyDevices.contains(ip)) {
                notReadyDevices << ip;
            }
        }
    }
    //логируем статус
    for (const QString &ip : readyDevices) {
        qDebug() << "[INIT] Устройство готов к записи:" << ip;
        logMessage("Устройство " + ip + " принял A5A5 — готов к записи.");
    }

    for (const QString &ip : notReadyDevices) {
        qDebug() << "[INIT] Устройство НЕ получил A5A5:" << ip;
        logMessage("ПРЕДУПРЕЖДЕНИЕ: Устройство " + ip + " не подтвердил A5A5. Запись может быть невозможна.");
    }

    //если ни одно устройство не получило A5A5 — прерываем и кнопку возвращаем
    if (readyDevices.isEmpty()) {        
        setInitialValuesButton->setText("Неудача!");
        setInitialValuesButton->setStyleSheet(
                    "QPushButton { font-weight: bold; background-color: #baa6a9; color: #630011; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}"
        );
        QMessageBox::critical(this, "Запись невозможна",
                              "Ни одно из целевых устройств не приняло сигнал A5A5.\n"
                              "Запись начальных значений отменена.\n"
                              "Проверьте связь и отправку сигнала A5A5.");

        restoreButtonAfterFailure(); //кнопка — не нажата
        return;
    }

    //есть хотя бы одно — можно продолжать
    if (!notReadyDevices.isEmpty()) {
        QMessageBox::warning(this, "Частичная готовность",
                             QString("Не все устройства подтвердили A5A5.\n"
                                     "Готовые: %1\n"
                                     "Не ответили: %2\n\n"
                                     "Продолжение возможно, но на неподтверждённые устройства данные могут не записаться.")
                             .arg(readyDevices.join(", "))
                             .arg(notReadyDevices.join(", ")));
    }
    QTimer::singleShot(10, [this, setMode]() {
        readStatusLabel->setText("Инициализация значений, подождите...");
        applyInitialValues(setMode); // всё выполнится здесь
    });
}

void MainWindow::applyInitialValues(bool setMode)
{
    //скрываем infoLabel, показываем progressBar
    infoLabel->setVisible(false);
    progressBar->setVisible(true);
    progressBar->setValue(0);
    progressBar->setFormat("Инициализация...");

    //обновляем интерфейс до начала работы
    QApplication::processEvents();

    qDebug() << "[INIT] Режим установки начальных значений:" << (setMode ? "установка" : "сброс");
    QMap<QString, quint16> registerMap;

    for (int row = 0; row < valuesModel.rowCount(); ++row) {
        QString source = valuesModel.index(row, 0).data().toString();
        QString moduleType = valuesModel.index(row, 1).data().toString();
        QString addressStr = valuesModel.index(row, 2).data().toString();
        quint16 valueFromSheet = valuesModel.index(row, 5).data().toUInt();

        qDebug()<<"Выгрузка данных: "<<source<<moduleType<<addressStr<<", значение:"<<QString::number(valueFromSheet);

        if (source.isEmpty() || moduleType.isEmpty() || addressStr.isEmpty()) {
            continue;
        }
        QString ip = sourceToIpMap.value(source);
        if (ip.isEmpty()) {
            qWarning() << "[INIT] Не найден IP для источника:" << source;
            continue;
        }
        QString storageKey = QString("%1_%2").arg(ip).arg(moduleType);
        qDebug()<<"!!!"<<storageKey;
        QStringList parts = addressStr.split(".");
        bool ok;
        if (parts.size() < 2) {
            qWarning() << "[INIT] Для DO требуется указать бит: 'адрес.бит'" << addressStr;
            continue;
        }
        int baseAddress = parts[0].toInt(&ok);

        if (moduleType == "DO") {
            if (!ok) {
                qWarning() << "[INIT] Неверный адрес DO:" << addressStr;
                continue;
            }
            int bitIndex = parts[1].toInt(&ok);
            if (!ok) {
                qWarning() << "[INIT] Неверный бит в адресе:" << parts[1];
                continue;
            }
            //ключ для группировки: ip + тип + базовый адрес
            QString regKey = QString("%1_%2_%3").arg(ip).arg(moduleType).arg(baseAddress);

            //инициализируем текущее значение регистра
            if (!registerMap.contains(regKey)) {
                quint16 current = valueStorage.contains(storageKey) && valueStorage[storageKey].contains(baseAddress)
                        ? valueStorage[storageKey][baseAddress]
                          : 0;
                registerMap[regKey] = current;
            }

            //устанавливаем или сбрасываем бит
            if (setMode && valueFromSheet) {
                registerMap[regKey] |= (1 << bitIndex);
            } else {
                registerMap[regKey] &= ~(1 << bitIndex);
            }
        }
        else if (moduleType == "AO") {
            if (!ok) {
                qWarning() << "[INIT] Неверный адрес AO:" << addressStr;
                continue;
            }
            //для AO значение устанавливается напрямую
            quint16 finalValue = setMode ? valueFromSheet : 0;

            //сохраняем в хранилище
            valueStorage[storageKey][baseAddress] = finalValue;

            //отправляем и обновляем UI
            handleAlgorithmResult(ip, moduleType, baseAddress, finalValue);

            qDebug() << "[INIT] Установлено AO значение:" << ip << baseAddress << "=" << finalValue;
        }
        else {
            qWarning() << "[INIT] Неподдерживаемый тип модуля:" << moduleType;
            continue;
        }
    }
    //отправка DO
    progressBar->setValue(60);
    progressBar->setFormat(" Отправка в контроллеры...");
    int doCount = registerMap.size();
    int sent = 0;

    QApplication::processEvents();
    //отправляем все DO
    for (auto it = registerMap.begin(); it != registerMap.end(); ++it) {
        QStringList keyParts = it.key().split("_");
        if (keyParts.size() != 3) continue;

        QString ip = keyParts[0];
        int baseAddress = keyParts[2].toInt();
        quint16 finalValue = it.value();

        int progress = 10 + (88 * (++sent)) / qMax(1, doCount);
        progressBar->setValue(progress);

        //обновляем текст
        progressBar->setFormat(QString(" Отправка значений %1%...").arg((sent*100)/doCount));
        //progressBar->setFormat(QString(" Отправка %1/%2...").arg(sent).arg(doCount));

        //даем GUI шанс отрисоваться
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

        QString storageKey = QString("%1_%2").arg(ip).arg("DO");
        valueStorage[storageKey][baseAddress] = finalValue;

        handleAlgorithmResult(ip, "DO", baseAddress, finalValue);
    }

    //финальное состояние
    progressBar->setValue(100);
    progressBar->setFormat(" Готово");
    QApplication::processEvents();

    //пауза, чтобы пользователь увидел "100%"
    QThread::msleep(50);
    QApplication::processEvents();
    //после успеха: запоминаем противоположный режим
    lastSetMode = !setMode;
    updateButtonAfterSuccess(lastSetMode); //инвертируем режим
    QMessageBox::information(this,
                             setMode ? "Начальные значения установлены" : "Начальные значения сброшены",
                             setMode ?
                                 "Процесс установки начальных значений завершен.\nАлгоритмы готовы к работе." :
                                 "Процесс сброса начальных значений завершен.\nАлгоритмы готовы к работе.");

    logMessage(setMode ?
                   "Начальные значения установлены." :
                   "Начальные значения сброшены.");
    progressBar->setVisible(false);
    infoLabel->setVisible(true);
}

void MainWindow::updateButtonAfterSuccess(bool shouldSet)
{
    setInitialValuesButton->setChecked(shouldSet);
    if (shouldSet) {
        setInitialValuesButton->setText("Установить\nначальные\nзначения");
        setInitialValuesButton->setStyleSheet(
                    "QPushButton { font-weight: bold; background-color: #d6ffec; color: #595c55; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}"
        );
    } else {
        setInitialValuesButton->setText("Сбросить\nначальные\nзначения");
        setInitialValuesButton->setStyleSheet(
                    "QPushButton { font-weight: bold; background-color: #f5e9e9; color: #595c55; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}"
        );
    }
    setInitialValuesButton->setEnabled(true);
    readStatusLabel->setText("Ожидание получения входных сигналов...");
    writeStatusLabel->setText("Ожидание ответного изменения значений...");
}

void MainWindow::restoreButtonAfterFailure()
{
    //возврат стилей кнопки в зависимости от содержания
    if (lastSetMode) {
        setInitialValuesButton->setChecked(false);
        setInitialValuesButton->setText("Установить\nначальные\nзначения");
        setInitialValuesButton->setStyleSheet(
                    "QPushButton { font-weight: bold; background-color: #d6ffec; color: #595c55; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}"
        );
    } else {
        setInitialValuesButton->setChecked(true);
        setInitialValuesButton->setText("Сбросить\nначальные\nзначения");
        setInitialValuesButton->setStyleSheet(
                    "QPushButton { font-weight: bold; background-color: #f5e9e9; color: #595c55; border: 1px solid #ded9d9; padding: 5px; border-radius: 5px;}"
        );
    }
    setInitialValuesButton->setEnabled(true);
    readStatusLabel->setText("Ожидание получения входных сигналов...");
    writeStatusLabel->setText("Ожидание ответного изменения значений...");
}
