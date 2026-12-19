#include "mainwindow.h"

/**
 * @brief Constructs the MainWindow and bootstraps all application subsystems.
 */
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    setWindowTitle("Finance Manager");

    setupDatabase();
    setupModel();
    setupFlexibleUI();
    setupMenuBar();

    updateChart();
}

/**
 * @brief Destructor that ensures the SQLite database connection is closed safely.
 */
MainWindow::~MainWindow()
{
    if (db.isOpen()) {
        db.close();
    }
}

/**
 * @brief Handles the window close event to release database resources cleanly.
 */
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (db.isOpen()) {
        db.close();
    }

    event->accept();
}

/**
 * @brief Opens the local SQLite database and creates the normalized schema if needed.
 */
void MainWindow::setupDatabase()
{
    db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(QDir::currentPath() + "/expenses.db");

    if (!db.open()) {
        QMessageBox::critical(this, "Database Error", db.lastError().text());
        return;
    }

    QSqlQuery query;
    query.exec("CREATE TABLE IF NOT EXISTS projects (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT UNIQUE)");
    query.exec("CREATE TABLE IF NOT EXISTS categories (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT UNIQUE)");
    query.exec("CREATE TABLE IF NOT EXISTS expenses ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "date_val TEXT, "
               "project_id INTEGER, "
               "category_id INTEGER, "
               "description TEXT, "
               "amount REAL, "
               "FOREIGN KEY(project_id) REFERENCES projects(id), "
               "FOREIGN KEY(category_id) REFERENCES categories(id))");
}

/**
 * @brief Fetches all remaining SQLite batches into expenseModel so proxy filtering and charts see 100% of records.
 */
void MainWindow::fetchAllModelRows()
{
    if (!expenseModel) {
        return;
    }
    while (expenseModel->canFetchMore()) {
        expenseModel->fetchMore();
    }
}

/**
 * @brief Configures the relational table model and inserts ExpenseFilterProxyModel on top of it.
 */
void MainWindow::setupModel()
{
    expenseModel = new ExpenseTableModel(this, db);
    expenseModel->setTable("expenses");

    // Map foreign key columns (2 = project_id, 3 = category_id) to their lookup names
    expenseModel->setRelation(2, QSqlRelation("projects", "id", "name"));
    expenseModel->setRelation(3, QSqlRelation("categories", "id", "name"));

    expenseModel->setHeaderData(1, Qt::Horizontal, "Date");
    expenseModel->setHeaderData(2, Qt::Horizontal, "Project/Site");
    expenseModel->setHeaderData(3, Qt::Horizontal, "Category");
    expenseModel->setHeaderData(4, Qt::Horizontal, "Description");
    expenseModel->setHeaderData(5, Qt::Horizontal, "Amount");

    expenseModel->setEditStrategy(QSqlTableModel::OnFieldChange);
    expenseModel->select();
    fetchAllModelRows();

    // Insert custom multi-criteria proxy model between expenseModel and ledgerView
    expenseProxyModel = new ExpenseFilterProxyModel(this);
    expenseProxyModel->setSourceModel(expenseModel);
    expenseProxyModel->setDynamicSortFilter(true);

    // Refresh filter bounds and charts on actual data edits (ignore pure visual-role updates)
    connect(expenseModel, &QSqlTableModel::dataChanged, this,
            [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
                if (roles.isEmpty() || roles.contains(Qt::DisplayRole) || roles.contains(Qt::EditRole)) {
                    syncFilterControlsWithDatabase(false);
                    updateChart();
                }
            });
}

/**
 * @brief Builds the application menu bar (File, Edit, Help) and top toolbar.
 */
void MainWindow::setupMenuBar()
{
    QStyle *style = QApplication::style();
    // --- QAction functions for data manipulation and data analysis ---
    QAction *newAction = new QAction(style->standardIcon(QStyle::SP_FileIcon), "Clear Database", this);
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::onClearDatabase);

    QAction *openAction = new QAction(style->standardIcon(QStyle::SP_DirOpenIcon), "Open File ...", this);
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::onOpenFile);

    QAction *saveCurrentAction = new QAction(style->standardIcon(QStyle::SP_DialogSaveButton), "Save", this);
    saveCurrentAction->setShortcut(QKeySequence::Save);
    connect(saveCurrentAction, &QAction::triggered, this, &MainWindow::onSaveCurrentFile);

    QAction *saveAction = new QAction(style->standardIcon(QStyle::SP_ArrowDown), "Save to File ...", this);
    saveAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    connect(saveAction, &QAction::triggered, this, &MainWindow::onSaveFile);

    QAction *exitAction = new QAction(style->standardIcon(QStyle::SP_DialogCloseButton), "Exit", this);
    exitAction->setShortcut(QKeySequence::Quit);
    connect(exitAction, &QAction::triggered, this, &MainWindow::onExit);

    QAction *deleteAction = new QAction(style->standardIcon(QStyle::SP_TrashIcon), "Delete Selected Record", this);
    deleteAction->setShortcut(QKeySequence::Delete);
    connect(deleteAction, &QAction::triggered, this, &MainWindow::onDeleteSelected);

    QAction *sortAction = new QAction(style->standardIcon(QStyle::SP_BrowserReload), "Sort Ledger...", this);
    connect(sortAction, &QAction::triggered, this, &MainWindow::onSortLedger);

    QAction *findAction = new QAction(QIcon::fromTheme("edit-find-replace", style->standardIcon(QStyle::SP_FileDialogContentsView)), "Find and Replace...", this);
    findAction->setShortcut(QKeySequence::Find);
    connect(findAction, &QAction::triggered, this, &MainWindow::onToggleFindReplace);

    QAction *totalSpendingAction = new QAction(style->standardIcon(QStyle::SP_DialogApplyButton), "Total Spending", this);
    connect(totalSpendingAction, &QAction::triggered, this, &MainWindow::onCalculateTotalSpending);

    QAction *statsAction = new QAction(style->standardIcon(QStyle::SP_FileDialogDetailedView), "Ledger Statistics", this);
    connect(statsAction, &QAction::triggered, this, &MainWindow::onGenerateStats);

    QAction *statDistAction = new QAction(style->standardIcon(QStyle::SP_FileDialogInfoView), "Statistical Distribution", this);
    connect(statDistAction, &QAction::triggered, this, &MainWindow::onShowStatisticalDistribution);

    QAction *selectedFilteredTotalAction = new QAction(style->standardIcon(QStyle::SP_DialogApplyButton),"Sum Selected (Filtered)",this);
    selectedFilteredTotalAction->setToolTip("Calculate the sum of selected database records matching a filter function");
    connect(selectedFilteredTotalAction, &QAction::triggered,this, &MainWindow::onCalculateSelectedFilteredAmount);

    anomalyDetectionAction = new QAction(style->standardIcon(QStyle::SP_MessageBoxWarning), "Anomaly Detection", this);
    anomalyDetectionAction->setCheckable(true);
    anomalyDetectionAction->setToolTip("Highlight outlier transactions (|x - μ| > 2σ or > Q3 + 1.5×IQR) in the ledger");
    connect(anomalyDetectionAction, &QAction::toggled, this, &MainWindow::onToggleAnomalyDetection);

    liveFilterAction = new QAction(
        QIcon::fromTheme("view-filter", style->standardIcon(QStyle::SP_FileDialogListView)),
        "Live Multi-Criteria Filtering",
        this);
    liveFilterAction->setCheckable(true);
    liveFilterAction->setToolTip("Filter ledger and Visual Dashboard in real time by date range, projects, categories, amount range, and keyword");
    connect(liveFilterAction, &QAction::toggled, this, &MainWindow::onToggleLiveFiltering);

    PrintDataReport = new QAction(
        QIcon::fromTheme("document-print", style->standardIcon(QStyle::SP_FileDialogDetailedView)),
        "Print Data Report...",
        this);
    PrintDataReport->setShortcut(QKeySequence::Print);
    PrintDataReport->setToolTip("Export a comprehensive PDF data report of the entire database");
    connect(PrintDataReport, &QAction::triggered, this, &MainWindow::onPrintDataReport);

    // --- File Menu ---
    QMenu *fileMenu = menuBar()->addMenu("File");
    fileMenu->addAction(newAction);
    fileMenu->addAction(openAction);
    fileMenu->addAction(saveCurrentAction);
    fileMenu->addAction(saveAction);

    fileMenu->addSeparator();

    fileMenu->addAction(PrintDataReport);

    fileMenu->addSeparator();

    fileMenu->addAction(exitAction);

    // --- Edit Menu ---
    QMenu *editMenu = menuBar()->addMenu("Edit");
    editMenu->addAction(deleteAction);

    // --- View Menu ---
    QMenu *viewMenu = menuBar()->addMenu("View");
    viewMenu->addAction(sortAction);
    viewMenu->addAction(findAction);

    viewMenu->addSeparator();

    viewMenu->addAction(totalSpendingAction);
    viewMenu->addAction(selectedFilteredTotalAction);
    viewMenu->addAction(statDistAction);
    viewMenu->addAction(anomalyDetectionAction);

    viewMenu->addSeparator();

    viewMenu->addAction(liveFilterAction);

    // --- Help Menu ---
    QMenu *helpMenu = menuBar()->addMenu("Help");
    QAction *aboutAction = new QAction(style->standardIcon(QStyle::SP_MessageBoxInformation), "About", this);
    connect(aboutAction, &QAction::triggered, this, &MainWindow::onAbout);
    helpMenu->addAction(aboutAction);

    // --- Main Toolbar ---
    QToolBar *mainToolBar = new QToolBar("Main Toolbar", this);
    mainToolBar->setMovable(false);
    mainToolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    this->addToolBar(Qt::TopToolBarArea, mainToolBar);

    // Basic function for data.
    mainToolBar->addAction(newAction);
    mainToolBar->addAction(deleteAction);

    mainToolBar->addSeparator();

    // Basic functions for data analysis.
    mainToolBar->addAction(totalSpendingAction);
    mainToolBar->addAction(selectedFilteredTotalAction);
    mainToolBar->addAction(statsAction);
    mainToolBar->addAction(statDistAction);
    mainToolBar->addAction(anomalyDetectionAction);

    mainToolBar->addSeparator();

    // Advanced functions for data analysis.
    mainToolBar->addAction(findAction);
    mainToolBar->addAction(liveFilterAction);
}

/**
 * @brief Constructs the collapsible Live Multi-Criteria Filter Panel and the three-tab workspace.
 */
void MainWindow::setupFlexibleUI()
{
    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget());

    // =========================================================================
    // COLLAPSIBLE LIVE MULTI-CRITERIA FILTER PANEL (shared by Ledger & Dashboard)
    // =========================================================================
    filterPanelWidget = new QGroupBox("Live Multi-Criteria Filtering (QSortFilterProxyModel)", this);
    QVBoxLayout *filterOuterLayout = new QVBoxLayout(filterPanelWidget);
    filterOuterLayout->setSpacing(6);

    // Row 1: Keyword search, Date range (start/end), Match status, Reset
    QHBoxLayout *filterTopRow = new QHBoxLayout();

    QLabel *keywordLabel = new QLabel("Keyword:");
    filterKeywordEdit = new QLineEdit();
    filterKeywordEdit->setPlaceholderText("Search description, project, category, date, or amount...");
    filterKeywordEdit->setClearButtonEnabled(true);
    connect(filterKeywordEdit, &QLineEdit::textChanged, this, &MainWindow::onFilterCriteriaChanged);

    filterDateEnabledCheck = new QCheckBox("Date Range:");
    filterDateEnabledCheck->setChecked(true);
    connect(filterDateEnabledCheck, &QCheckBox::toggled, this, &MainWindow::onFilterCriteriaChanged);

    filterStartDateEdit = new QDateEdit(QDate::currentDate());
    filterStartDateEdit->setCalendarPopup(true);
    filterStartDateEdit->setDisplayFormat("yyyy-MM-dd");
    connect(filterStartDateEdit, &QDateEdit::dateChanged, this, &MainWindow::onFilterStartDateChanged);

    QLabel *dateToLabel = new QLabel("to");

    filterEndDateEdit = new QDateEdit(QDate::currentDate());
    filterEndDateEdit->setCalendarPopup(true);
    filterEndDateEdit->setDisplayFormat("yyyy-MM-dd");
    connect(filterEndDateEdit, &QDateEdit::dateChanged, this, &MainWindow::onFilterEndDateChanged);

    filterStatusLabel = new QLabel("Showing 0 of 0 records");
    filterStatusLabel->setStyleSheet("font-weight: bold;");

    QPushButton *resetFiltersBtn = new QPushButton("Reset Filters");
    connect(resetFiltersBtn, &QPushButton::clicked, this, &MainWindow::onResetFilters);

    filterTopRow->addWidget(keywordLabel);
    filterTopRow->addWidget(filterKeywordEdit, 2);
    filterTopRow->addSpacing(10);
    filterTopRow->addWidget(filterDateEnabledCheck);
    filterTopRow->addWidget(filterStartDateEdit);
    filterTopRow->addWidget(dateToLabel);
    filterTopRow->addWidget(filterEndDateEdit);
    filterTopRow->addSpacing(10);
    filterTopRow->addWidget(filterStatusLabel);
    filterTopRow->addWidget(resetFiltersBtn);

    filterOuterLayout->addLayout(filterTopRow);

    // Row 2: Multi-select Projects, Multi-select Categories, Min/Max Amount Sliders
    QHBoxLayout *filterBottomRow = new QHBoxLayout();

    // Projects multi-select list
    QVBoxLayout *projFilterLayout = new QVBoxLayout();
    QHBoxLayout *projHeaderLayout = new QHBoxLayout();
    projHeaderLayout->addWidget(new QLabel("Projects:"));
    projHeaderLayout->addStretch();
    QPushButton *projAllBtn = new QPushButton("All");
    QPushButton *projNoneBtn = new QPushButton("None");
    projAllBtn->setMaximumWidth(45);
    projNoneBtn->setMaximumWidth(50);
    connect(projAllBtn, &QPushButton::clicked, this, &MainWindow::onSelectAllProjects);
    connect(projNoneBtn, &QPushButton::clicked, this, &MainWindow::onClearAllProjects);
    projHeaderLayout->addWidget(projAllBtn);
    projHeaderLayout->addWidget(projNoneBtn);

    filterProjectsList = new QListWidget();
    filterProjectsList->setMaximumHeight(85);
    filterProjectsList->setSelectionMode(QAbstractItemView::NoSelection);
    connect(filterProjectsList, &QListWidget::itemChanged, this, &MainWindow::onFilterCriteriaChanged);

    projFilterLayout->addLayout(projHeaderLayout);
    projFilterLayout->addWidget(filterProjectsList);

    // Categories multi-select list
    QVBoxLayout *catFilterLayout = new QVBoxLayout();
    QHBoxLayout *catHeaderLayout = new QHBoxLayout();
    catHeaderLayout->addWidget(new QLabel("Categories:"));
    catHeaderLayout->addStretch();
    QPushButton *catAllBtn = new QPushButton("All");
    QPushButton *catNoneBtn = new QPushButton("None");
    catAllBtn->setMaximumWidth(45);
    catNoneBtn->setMaximumWidth(50);
    connect(catAllBtn, &QPushButton::clicked, this, &MainWindow::onSelectAllCategories);
    connect(catNoneBtn, &QPushButton::clicked, this, &MainWindow::onClearAllCategories);
    catHeaderLayout->addWidget(catAllBtn);
    catHeaderLayout->addWidget(catNoneBtn);

    filterCategoriesList = new QListWidget();
    filterCategoriesList->setMaximumHeight(85);
    filterCategoriesList->setSelectionMode(QAbstractItemView::NoSelection);
    connect(filterCategoriesList, &QListWidget::itemChanged, this, &MainWindow::onFilterCriteriaChanged);

    catFilterLayout->addLayout(catHeaderLayout);
    catFilterLayout->addWidget(filterCategoriesList);

    // Min / Max Amount Sliders
    QGridLayout *amountSliderLayout = new QGridLayout();
    QLabel *minSliderLabel = new QLabel("Min Amount:");
    minAmountSlider = new QSlider(Qt::Horizontal);
    minAmountValueLabel = new QLabel("R 0.00");
    minAmountValueLabel->setMinimumWidth(90);
    minAmountValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(minAmountSlider, &QSlider::valueChanged, this, &MainWindow::onMinAmountSliderChanged);

    QLabel *maxSliderLabel = new QLabel("Max Amount:");
    maxAmountSlider = new QSlider(Qt::Horizontal);
    maxAmountValueLabel = new QLabel("R 100.00");
    maxAmountValueLabel->setMinimumWidth(90);
    maxAmountValueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(maxAmountSlider, &QSlider::valueChanged, this, &MainWindow::onMaxAmountSliderChanged);

    amountSliderLayout->addWidget(minSliderLabel, 0, 0);
    amountSliderLayout->addWidget(minAmountSlider, 0, 1);
    amountSliderLayout->addWidget(minAmountValueLabel, 0, 2);
    amountSliderLayout->addWidget(maxSliderLabel, 1, 0);
    amountSliderLayout->addWidget(maxAmountSlider, 1, 1);
    amountSliderLayout->addWidget(maxAmountValueLabel, 1, 2);

    filterBottomRow->addLayout(projFilterLayout, 1);
    filterBottomRow->addLayout(catFilterLayout, 1);
    filterBottomRow->addLayout(amountSliderLayout, 2);

    filterOuterLayout->addLayout(filterBottomRow);
    filterPanelWidget->setVisible(false);
    mainLayout->addWidget(filterPanelWidget);

    mainTabWidget = new QTabWidget(this);

    // =========================================================================
    // TAB 1: Expense Entry Form
    // =========================================================================
    QWidget *entryTab = new QWidget();
    QVBoxLayout *entryLayout = new QVBoxLayout(entryTab);
    QGroupBox *formGroup = new QGroupBox("New Expense Record");
    QFormLayout *formLayout = new QFormLayout(formGroup);

    dateEdit = new QDateEdit(QDate::currentDate());
    dateEdit->setCalendarPopup(true);

    projectCombo = new QComboBox();
    projectCombo->setEditable(true);

    categoryCombo = new QComboBox();
    categoryCombo->setEditable(true);

    QRegularExpression nameRegex("^[a-zA-Z0-9\\s\\-_]+$");
    QRegularExpressionValidator *nameValidator = new QRegularExpressionValidator(nameRegex, this);
    projectCombo->lineEdit()->setValidator(nameValidator);
    categoryCombo->lineEdit()->setValidator(nameValidator);

    reloadLookupCombos();

    amountSpin = new QDoubleSpinBox();
    amountSpin->setMaximum(9999999.99);
    amountSpin->setPrefix("R ");

    descriptionEdit = new QLineEdit();
    QRegularExpression descRegex("^[a-zA-Z0-9\\s\\-_.,'\"()]+$");
    QRegularExpressionValidator *descValidator = new QRegularExpressionValidator(descRegex, this);
    descriptionEdit->setValidator(descValidator);

    formLayout->addRow("Date:", dateEdit);
    formLayout->addRow("Project:", projectCombo);
    formLayout->addRow("Expense Category:", categoryCombo);
    formLayout->addRow("Description:", descriptionEdit);
    formLayout->addRow("Amount:", amountSpin);

    QPushButton *saveBtn = new QPushButton(QApplication::style()->standardIcon(QStyle::SP_DialogOkButton), "Record Expense");
    connect(saveBtn, &QPushButton::clicked, this, &MainWindow::onAddExpenseClicked);

    entryLayout->addWidget(formGroup);
    entryLayout->addWidget(saveBtn, 0, Qt::AlignRight);
    entryLayout->addStretch();

    // =========================================================================
    // TAB 2: Ledger View & Collapsible Find/Replace Bar
    // =========================================================================
    QWidget *ledgerTab = new QWidget();
    QVBoxLayout *ledgerLayout = new QVBoxLayout(ledgerTab);

    ledgerView = new QTableView();
    ledgerView->setModel(expenseProxyModel);
    ledgerView->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ledgerView->setAlternatingRowColors(true);
    ledgerView->hideColumn(0); // Hide the internal auto-increment primary key column
    ledgerLayout->addWidget(ledgerView);

    findReplaceWidget = new QWidget();
    QGridLayout *searchLayout = new QGridLayout(findReplaceWidget);
    searchLayout->setContentsMargins(0, 5, 0, 0);

    QLabel *findLabel = new QLabel("Find:");
    findInput = new QLineEdit();
    findInput->setPlaceholderText("Find");
    findInput->setClearButtonEnabled(true);
    connect(findInput, &QLineEdit::textChanged, this, &MainWindow::performSearch);

    QPushButton *btnFindPrev = new QPushButton("Find Previous");
    QPushButton *btnFindNext = new QPushButton("Find Next");
    QPushButton *btnSelectAll = new QPushButton("Select All");

    connect(btnFindPrev, &QPushButton::clicked, this, &MainWindow::onFindPrevious);
    connect(btnFindNext, &QPushButton::clicked, this, &MainWindow::onFindNext);
    connect(btnSelectAll, &QPushButton::clicked, this, &MainWindow::onSelectAllMatches);

    searchLayout->addWidget(findLabel, 0, 0);
    searchLayout->addWidget(findInput, 0, 1);
    searchLayout->addWidget(btnFindPrev, 0, 2);
    searchLayout->addWidget(btnFindNext, 0, 3);
    searchLayout->addWidget(btnSelectAll, 0, 4);

    QLabel *replaceLabel = new QLabel("Replace with:");
    replaceInput = new QLineEdit();
    QPushButton *btnReplace = new QPushButton("Replace");
    QPushButton *btnReplaceFind = new QPushButton("Replace && Find");
    QPushButton *btnReplaceAll = new QPushButton("Replace All");

    connect(btnReplace, &QPushButton::clicked, this, &MainWindow::onReplace);
    connect(btnReplaceFind, &QPushButton::clicked, this, &MainWindow::onReplaceAndFind);
    connect(btnReplaceAll, &QPushButton::clicked, this, &MainWindow::onReplaceAll);

    searchLayout->addWidget(replaceLabel, 1, 0);
    searchLayout->addWidget(replaceInput, 1, 1);
    searchLayout->addWidget(btnReplace, 1, 2);
    searchLayout->addWidget(btnReplaceFind, 1, 3);
    searchLayout->addWidget(btnReplaceAll, 1, 4);

    ledgerLayout->addWidget(findReplaceWidget);
    findReplaceWidget->setVisible(false);

    // =========================================================================
    // TAB 3: Visual Dashboard (Pie, Line, and Stacked Bar Charts)
    // =========================================================================
    QWidget *dashboardTab = new QWidget();
    QVBoxLayout *dashboardLayout = new QVBoxLayout(dashboardTab);

    chartTypeCombo = new QComboBox();
    chartTypeCombo->addItems({"Expenses by Category (Pie Chart)",
                              "Cash Flow over Time (Line Chart)",
                              "Expenses by Project & Category (Stacked Bar)"});
    connect(chartTypeCombo, &QComboBox::currentIndexChanged, this, &MainWindow::onChartTypeChanged);
    dashboardLayout->addWidget(chartTypeCombo);

    chartStack = new QStackedWidget();

    // --- Chart 0: Category Pie Chart ---
    categorySeries = new QPieSeries();
    connect(categorySeries, &QPieSeries::clicked, this, &MainWindow::onPieSliceClicked);
    pieChart = new QChart();
    pieChart->addSeries(categorySeries);
    pieChart->setTitle("Expenses by Category");
    pieChart->setAnimationOptions(QChart::SeriesAnimations);
    pieChart->legend()->setAlignment(Qt::AlignRight);
    pieChartView = new QChartView(pieChart);
    pieChartView->setRenderHint(QPainter::Antialiasing);
    chartStack->addWidget(pieChartView);

    // --- Chart 1: Cash Flow Line Chart ---
    timeSeries = new QLineSeries();
    timeSeries->setName("Total Expenses");
    lineChart = new QChart();
    lineChart->addSeries(timeSeries);
    lineChart->setTitle("Cash Flow Over Time");
    lineChart->setAnimationOptions(QChart::SeriesAnimations);

    axisX = new QDateTimeAxis();
    axisX->setTickCount(5);
    axisX->setFormat("yyyy-MM-dd");
    axisX->setTitleText("Date");
    lineChart->addAxis(axisX, Qt::AlignBottom);
    timeSeries->attachAxis(axisX);

    axisY = new QValueAxis();
    axisY->setLabelFormat("R %.2f");
    axisY->setTitleText("Amount Spent");
    lineChart->addAxis(axisY, Qt::AlignLeft);
    timeSeries->attachAxis(axisY);
    lineChartView = new QChartView(lineChart);
    lineChartView->setRenderHint(QPainter::Antialiasing);
    chartStack->addWidget(lineChartView);

    // --- Chart 2: Stacked Bar Chart ---
    barSeries = new QStackedBarSeries();
    barChart = new QChart();
    barChart->addSeries(barSeries);
    barChart->setTitle("Expenses Grouped by Project (Stacked by Category)");
    barChart->setAnimationOptions(QChart::SeriesAnimations);

    barAxisX = new QBarCategoryAxis();
    barChart->addAxis(barAxisX, Qt::AlignBottom);
    barSeries->attachAxis(barAxisX);

    barAxisY = new QValueAxis();
    barAxisY->setLabelFormat("R %.2f");
    barAxisY->setTitleText("Total Amount");
    barChart->addAxis(barAxisY, Qt::AlignLeft);
    barSeries->attachAxis(barAxisY);

    barChartView = new QChartView(barChart);
    barChartView->setRenderHint(QPainter::Antialiasing);
    chartStack->addWidget(barChartView);

    dashboardLayout->addWidget(chartStack);

    mainTabWidget->addTab(entryTab, "Data Entry");
    mainTabWidget->addTab(ledgerTab, "Ledger Reports");
    mainTabWidget->addTab(dashboardTab, "Visual Dashboard");

    mainLayout->addWidget(mainTabWidget, 1);

    syncFilterControlsWithDatabase(true);
}

/**
 * @brief Reloads the Data Entry project/category combo boxes from SQLite.
 */
void MainWindow::reloadLookupCombos()
{
    if (!projectCombo || !categoryCombo) {
        return;
    }

    const QString prevProj = projectCombo->currentText();
    const QString prevCat = categoryCombo->currentText();

    projectCombo->clear();
    QSqlQuery q("SELECT name FROM projects ORDER BY name ASC");
    while (q.next()) {
        projectCombo->addItem(q.value(0).toString());
    }
    if (!prevProj.isEmpty()) {
        projectCombo->setCurrentText(prevProj);
    }

    categoryCombo->clear();
    q.exec("SELECT name FROM categories ORDER BY name ASC");
    while (q.next()) {
        categoryCombo->addItem(q.value(0).toString());
    }
    if (!prevCat.isEmpty()) {
        categoryCombo->setCurrentText(prevCat);
    }
}

/**
 * @brief Synchronizes filter lists, date bounds, and amount slider ranges with SQLite contents.
 */
void MainWindow::syncFilterControlsWithDatabase(bool resetSelections)
{
    if (!filterPanelWidget) {
        return;
    }

    // 1. Sync multi-select Projects list
    {
        QSet<QString> prevAll;
        QSet<QString> prevChecked;
        for (int i = 0; i < filterProjectsList->count(); ++i) {
            const QListWidgetItem *item = filterProjectsList->item(i);
            prevAll.insert(item->text());
            if (item->checkState() == Qt::Checked) {
                prevChecked.insert(item->text());
            }
        }
        const bool allPreviouslyChecked = prevAll.isEmpty() || (prevChecked.size() == prevAll.size());

        QSignalBlocker blocker(filterProjectsList);
        filterProjectsList->clear();

        QSqlQuery q("SELECT name FROM projects ORDER BY name ASC");
        while (q.next()) {
            const QString name = q.value(0).toString();
            QListWidgetItem *item = new QListWidgetItem(name, filterProjectsList);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            const bool isNew = !prevAll.contains(name);
            const bool checked = resetSelections || allPreviouslyChecked || prevChecked.contains(name) || isNew;
            item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    }

    // 2. Sync multi-select Categories list
    {
        QSet<QString> prevAll;
        QSet<QString> prevChecked;
        for (int i = 0; i < filterCategoriesList->count(); ++i) {
            const QListWidgetItem *item = filterCategoriesList->item(i);
            prevAll.insert(item->text());
            if (item->checkState() == Qt::Checked) {
                prevChecked.insert(item->text());
            }
        }
        const bool allPreviouslyChecked = prevAll.isEmpty() || (prevChecked.size() == prevAll.size());

        QSignalBlocker blocker(filterCategoriesList);
        filterCategoriesList->clear();

        QSqlQuery q("SELECT name FROM categories ORDER BY name ASC");
        while (q.next()) {
            const QString name = q.value(0).toString();
            QListWidgetItem *item = new QListWidgetItem(name, filterCategoriesList);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            const bool isNew = !prevAll.contains(name);
            const bool checked = resetSelections || allPreviouslyChecked || prevChecked.contains(name) || isNew;
            item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    }

    // 3. Query dataset date & amount bounds
    QDate dbMinDate = QDate::currentDate();
    QDate dbMaxDate = QDate::currentDate();
    double dbMaxAmount = 100.0;

    QSqlQuery boundsQuery("SELECT MIN(date_val), MAX(date_val), MAX(amount) FROM expenses");
    if (boundsQuery.next()) {
        const QDate minD = QDate::fromString(boundsQuery.value(0).toString(), "yyyy-MM-dd");
        const QDate maxD = QDate::fromString(boundsQuery.value(1).toString(), "yyyy-MM-dd");
        if (minD.isValid()) {
            dbMinDate = minD;
        }
        if (maxD.isValid()) {
            dbMaxDate = maxD;
        }
        if (!boundsQuery.value(2).isNull()) {
            dbMaxAmount = std::max(1.0, boundsQuery.value(2).toDouble());
        }
    }

    // 4. Sync Date Range controls
    if (resetSelections || !dateFilterCustomized) {
        QSignalBlocker startBlocker(filterStartDateEdit);
        QSignalBlocker endBlocker(filterEndDateEdit);
        filterStartDateEdit->setDate(dbMinDate);
        filterEndDateEdit->setDate(dbMaxDate);

        if (resetSelections) {
            QSignalBlocker checkBlocker(filterDateEnabledCheck);
            filterDateEnabledCheck->setChecked(true);
            dateFilterCustomized = false;
        }
    }

    // 5. Sync Min/Max Amount Sliders
    const bool wasMinAtBottom = (minAmountSlider->maximum() == 0) || (minAmountSlider->value() <= minAmountSlider->minimum());
    const bool wasMaxAtTop = (maxAmountSlider->maximum() == 0) || (maxAmountSlider->value() >= maxAmountSlider->maximum());
    const double prevMinVal = minAmountSlider->value() / amountSliderScale;
    const double prevMaxVal = maxAmountSlider->value() / amountSliderScale;

    amountSliderScale = (dbMaxAmount > 10000000.0) ? 1.0 : 100.0;
    const int newMaxTicks = std::max(100, static_cast<int>(std::ceil(dbMaxAmount * amountSliderScale)));
    const int step = std::max(1, static_cast<int>(amountSliderScale));
    const int pageStep = std::max(step, newMaxTicks / 20);

    {
        QSignalBlocker minBlocker(minAmountSlider);
        QSignalBlocker maxBlocker(maxAmountSlider);

        minAmountSlider->setRange(0, newMaxTicks);
        maxAmountSlider->setRange(0, newMaxTicks);
        minAmountSlider->setSingleStep(step);
        minAmountSlider->setPageStep(pageStep);
        maxAmountSlider->setSingleStep(step);
        maxAmountSlider->setPageStep(pageStep);

        const int newMinTick = (resetSelections || wasMinAtBottom)
                                   ? 0
                                   : std::clamp(static_cast<int>(std::round(prevMinVal * amountSliderScale)), 0, newMaxTicks);
        const int newMaxTick = (resetSelections || wasMaxAtTop)
                                   ? newMaxTicks
                                   : std::clamp(static_cast<int>(std::round(prevMaxVal * amountSliderScale)), newMinTick, newMaxTicks);

        minAmountSlider->setValue(newMinTick);
        maxAmountSlider->setValue(newMaxTick);
    }
    updateAmountSliderLabels();

    if (resetSelections) {
        QSignalBlocker kwBlocker(filterKeywordEdit);
        filterKeywordEdit->clear();
    }

    applyFilterCriteriaToProxy();
}

/**
 * @brief Pushes the current UI filter controls into ExpenseFilterProxyModel.
 */
void MainWindow::applyFilterCriteriaToProxy()
{
    if (!expenseProxyModel || !filterPanelWidget) {
        return;
    }

    QSet<QString> selectedProjects;
    const bool filterProjects = filterProjectsList->count() > 0;
    for (int i = 0; i < filterProjectsList->count(); ++i) {
        const QListWidgetItem *item = filterProjectsList->item(i);
        if (item->checkState() == Qt::Checked) {
            selectedProjects.insert(item->text());
        }
    }

    QSet<QString> selectedCategories;
    const bool filterCategories = filterCategoriesList->count() > 0;
    for (int i = 0; i < filterCategoriesList->count(); ++i) {
        const QListWidgetItem *item = filterCategoriesList->item(i);
        if (item->checkState() == Qt::Checked) {
            selectedCategories.insert(item->text());
        }
    }

    const double minAmt = minAmountSlider->value() / amountSliderScale;
    const double maxAmt = maxAmountSlider->value() / amountSliderScale;

    expenseProxyModel->setFilterCriteria(
        filterDateEnabledCheck->isChecked(),
        filterStartDateEdit->date(),
        filterEndDateEdit->date(),
        filterProjects,
        selectedProjects,
        filterCategories,
        selectedCategories,
        minAmt,
        maxAmt,
        filterKeywordEdit->text());

    updateFilterStatusLabel();
}

/**
 * @brief Refreshes the currency labels paired with the Min/Max amount sliders.
 */
void MainWindow::updateAmountSliderLabels()
{
    if (!minAmountValueLabel || !maxAmountValueLabel) {
        return;
    }
    minAmountValueLabel->setText(QString("R %1").arg(minAmountSlider->value() / amountSliderScale, 0, 'f', 2));
    maxAmountValueLabel->setText(QString("R %1").arg(maxAmountSlider->value() / amountSliderScale, 0, 'f', 2));
}

/**
 * @brief Displays how many ledger records match the active filter slice.
 */
void MainWindow::updateFilterStatusLabel()
{
    if (!filterStatusLabel || !expenseModel || !expenseProxyModel) {
        return;
    }
    filterStatusLabel->setText(
        QString("Showing %1 of %2 records")
            .arg(expenseProxyModel->rowCount())
            .arg(expenseModel->rowCount()));
}

/**
 * @brief Batch-updates check states in a filter QListWidget without redundant repaints.
 */
void MainWindow::setListItemsChecked(QListWidget *listWidget, Qt::CheckState state)
{
    if (!listWidget) {
        return;
    }
    {
        QSignalBlocker blocker(listWidget);
        for (int i = 0; i < listWidget->count(); ++i) {
            listWidget->item(i)->setCheckState(state);
        }
    }
    onFilterCriteriaChanged();
}

/**
 * @brief Toggles the Live Multi-Criteria Filter panel and proxy filtering mode.
 */
void MainWindow::onToggleLiveFiltering(bool checked)
{
    if (!filterPanelWidget || !expenseProxyModel) {
        return;
    }

    // Invalidate stale proxy indices and active selection before row mapping changes
    currentMatches.clear();
    currentMatchIndex = -1;
    if (ledgerView) {
        ledgerView->clearSelection();
        ledgerView->setCurrentIndex(QModelIndex());
    }

    if (checked) {
        filterPanelWidget->setVisible(true);

        // Sync UI controls and push criteria while filtering is still off (single invalidation)
        syncFilterControlsWithDatabase(false);
        filterStartDateEdit->setEnabled(filterDateEnabledCheck->isChecked());
        filterEndDateEdit->setEnabled(filterDateEnabledCheck->isChecked());

        expenseProxyModel->setFilteringEnabled(true);
        updateChart();
        if (findReplaceWidget && findReplaceWidget->isVisible()) {
            performSearch();
        }
        statusBar()->showMessage("Live Multi-Criteria Filtering active.", 3000);
    } else {
        // Disable proxy filtering first so focus-out signals from hidden widgets
        // cannot trigger a redundant filtered update
        expenseProxyModel->setFilteringEnabled(false);
        filterPanelWidget->setVisible(false);

        updateChart();
        updateFilterStatusLabel();
        if (findReplaceWidget && findReplaceWidget->isVisible()) {
            performSearch();
        }
        statusBar()->showMessage("Live Multi-Criteria Filtering disabled (showing all records).", 3000);
    }
}

/**
 * @brief Applies updated filter criteria and refreshes the Visual Dashboard in real time.
 */
void MainWindow::onFilterCriteriaChanged()
{
    if (!expenseProxyModel || !filterPanelWidget) {
        return;
    }

    filterStartDateEdit->setEnabled(filterDateEnabledCheck->isChecked());
    filterEndDateEdit->setEnabled(filterDateEnabledCheck->isChecked());

    applyFilterCriteriaToProxy();

    if (expenseProxyModel->isFilteringEnabled()) {
        updateChart();
        if (findReplaceWidget && findReplaceWidget->isVisible()) {
            performSearch();
        }
    }
}

void MainWindow::onFilterStartDateChanged(const QDate &date)
{
    dateFilterCustomized = true;
    if (date > filterEndDateEdit->date()) {
        QSignalBlocker blocker(filterEndDateEdit);
        filterEndDateEdit->setDate(date);
    }
    onFilterCriteriaChanged();
}

void MainWindow::onFilterEndDateChanged(const QDate &date)
{
    dateFilterCustomized = true;
    if (date < filterStartDateEdit->date()) {
        QSignalBlocker blocker(filterStartDateEdit);
        filterStartDateEdit->setDate(date);
    }
    onFilterCriteriaChanged();
}

void MainWindow::onMinAmountSliderChanged(int value)
{
    if (value > maxAmountSlider->value()) {
        QSignalBlocker blocker(maxAmountSlider);
        maxAmountSlider->setValue(value);
    }
    updateAmountSliderLabels();
    onFilterCriteriaChanged();
}

void MainWindow::onMaxAmountSliderChanged(int value)
{
    if (value < minAmountSlider->value()) {
        QSignalBlocker blocker(minAmountSlider);
        minAmountSlider->setValue(value);
    }
    updateAmountSliderLabels();
    onFilterCriteriaChanged();
}

void MainWindow::onResetFilters()
{
    syncFilterControlsWithDatabase(true);
    updateChart();
    if (findReplaceWidget && findReplaceWidget->isVisible()) {
        performSearch();
    }
    statusBar()->showMessage("All filter criteria reset.", 3000);
}

void MainWindow::onSelectAllProjects()
{
    setListItemsChecked(filterProjectsList, Qt::Checked);
}

void MainWindow::onClearAllProjects()
{
    setListItemsChecked(filterProjectsList, Qt::Unchecked);
}

void MainWindow::onSelectAllCategories()
{
    setListItemsChecked(filterCategoriesList, Qt::Checked);
}

void MainWindow::onClearAllCategories()
{
    setListItemsChecked(filterCategoriesList, Qt::Unchecked);
}

/**
 * @brief Retrieves the primary key ID for a lookup value, inserting it if absent.
 */
int MainWindow::getOrInsertForeignKey(const QString &tableName, const QString &value)
{
    QSqlQuery query;
    query.prepare(QString("SELECT id FROM %1 WHERE name = :name").arg(tableName));
    query.bindValue(":name", value);
    query.exec();

    if (query.next()) {
        return query.value(0).toInt();
    }

    query.prepare(QString("INSERT INTO %1 (name) VALUES (:name)").arg(tableName));
    query.bindValue(":name", value);
    query.exec();
    return query.lastInsertId().toInt();
}

/**
 * @brief Exports all joined expense records from SQLite to a CSV-formatted file.
 */
bool MainWindow::saveDatabaseToFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Save Error", "Could not save to file: " + filePath);
        return false;
    }

    QTextStream out(&file);
    out << "Date,Project/Site,Category,Description,Amount\n";

    QSqlQuery query("SELECT e.date_val, p.name, c.name, e.description, e.amount "
                    "FROM expenses e "
                    "JOIN projects p ON e.project_id = p.id "
                    "JOIN categories c ON e.category_id = c.id");

    while (query.next()) {
        out << "\"" << query.value(0).toString() << "\",\""
            << query.value(1).toString() << "\",\""
            << query.value(2).toString() << "\",\""
            << query.value(3).toString() << "\",\""
            << query.value(4).toString() << "\"\n";
    }

    file.close();
    return true;
}

/**
 * @brief Computes a linearly interpolated percentile on a pre-sorted dataset.
 */
double MainWindow::calculatePercentile(const QVector<double> &sortedValues, double percentile)
{
    if (sortedValues.isEmpty()) {
        return 0.0;
    }
    if (sortedValues.size() == 1) {
        return sortedValues.first();
    }

    const double pos = percentile * static_cast<double>(sortedValues.size() - 1);
    const int lower = static_cast<int>(std::floor(pos));
    const int upper = static_cast<int>(std::ceil(pos));
    const double weight = pos - static_cast<double>(lower);

    return sortedValues[lower] + weight * (sortedValues[upper] - sortedValues[lower]);
}

/**
 * @brief Calculates distribution and anomaly metrics from the active ExpenseFilterProxyModel slice.
 */
ExpenseStats MainWindow::computeExpenseStats() const
{
    ExpenseStats stats;
    if (!expenseProxyModel) {
        return stats;
    }

    const int rowCount = expenseProxyModel->rowCount();
    stats.sortedAmounts.reserve(rowCount);

    for (int row = 0; row < rowCount; ++row) {
        const double val = expenseProxyModel->data(expenseProxyModel->index(row, 5), Qt::EditRole).toDouble();
        stats.sortedAmounts.append(val);
        stats.sum += val;
    }

    std::sort(stats.sortedAmounts.begin(), stats.sortedAmounts.end());
    stats.count = stats.sortedAmounts.size();
    if (stats.count == 0) {
        return stats;
    }

    stats.min = stats.sortedAmounts.first();
    stats.max = stats.sortedAmounts.last();
    stats.mean = stats.sum / static_cast<double>(stats.count);

    stats.q1 = calculatePercentile(stats.sortedAmounts, 0.25);
    stats.median = calculatePercentile(stats.sortedAmounts, 0.50);
    stats.q3 = calculatePercentile(stats.sortedAmounts, 0.75);
    stats.iqr = stats.q3 - stats.q1;

    double sumSqDiff = 0.0;
    for (double val : std::as_const(stats.sortedAmounts)) {
        const double diff = val - stats.mean;
        sumSqDiff += diff * diff;
    }
    stats.stdDev = std::sqrt(sumSqDiff / static_cast<double>(stats.count));

    stats.zLowerThreshold = stats.mean - 2.0 * stats.stdDev;
    stats.zUpperThreshold = stats.mean + 2.0 * stats.stdDev;
    stats.iqrUpperFence = stats.q3 + 1.5 * stats.iqr;

    constexpr double eps = 1e-9;
    for (double val : std::as_const(stats.sortedAmounts)) {
        const bool isZOutlier = (stats.stdDev > eps) && (std::abs(val - stats.mean) > (2.0 * stats.stdDev + eps));
        const bool isIqrOutlier = val > (stats.iqrUpperFence + eps);
        if (isZOutlier || isIqrOutlier) {
            stats.outlierCount++;
        }
    }

    return stats;
}

/**
 * @brief Re-synchronizes ExpenseTableModel anomaly thresholds if Anomaly Detection is active.
 */
void MainWindow::refreshAnomalyHighlighting()
{
    if (!anomalyDetectionAction || !anomalyDetectionAction->isChecked()) {
        return;
    }

    const ExpenseStats stats = computeExpenseStats();
    const bool valid = stats.count > 0;
    expenseModel->setAnomalyThresholds(valid, stats.mean, stats.stdDev, stats.iqrUpperFence, valid);
}

/**
 * @brief Renders the entire QChart via its QGraphicsScene at 2x resolution,
 *        preventing viewport clipping even when the chart's tab or stack page is hidden.
 */
QImage MainWindow::renderChartViewToImage(QChartView *chartView, const QSize &logicalSize)
{
    constexpr qreal scale = 2.0;
    const QSize pixelSize(static_cast<int>(logicalSize.width() * scale),
                          static_cast<int>(logicalSize.height() * scale));
    QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);

    if (!chartView || !chartView->chart() || !chartView->scene()) {
        return image;
    }

    QChart *chart = chartView->chart();
    QGraphicsScene *scene = chartView->scene();

    const QChart::AnimationOptions prevAnim = chart->animationOptions();
    const QPointF prevPos = chart->pos();
    const QRectF prevChartGeom = chart->geometry();
    const QRectF prevSceneRect = scene->sceneRect();

    const QRectF targetLogicalRect(QPointF(0, 0), QSizeF(logicalSize));
    chart->setAnimationOptions(QChart::NoAnimation);
    chart->setPos(0, 0);
    chart->resize(logicalSize);
    chart->setGeometry(targetLogicalRect);
    if (chart->layout()) {
        chart->layout()->invalidate();
        chart->layout()->activate();
    }
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

    const QRectF sourceRect = chart->sceneBoundingRect().united(targetLogicalRect);
    scene->setSceneRect(sourceRect);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    scene->render(&painter,
                  QRectF(0, 0, pixelSize.width(), pixelSize.height()),
                  sourceRect,
                  Qt::KeepAspectRatio);
    painter.end();

    // Restore live Visual Dashboard geometry
    chart->setPos(prevPos);
    chart->setGeometry(prevChartGeom);
    if (chart->layout()) {
        chart->layout()->invalidate();
        chart->layout()->activate();
    }
    scene->setSceneRect(prevSceneRect);
    chart->setAnimationOptions(prevAnim);

    return image;
}

/**
 * @brief Builds an off-screen frequency histogram matching onShowStatisticalDistribution()
 *        and renders the complete chart via QGraphicsScene at 2x resolution.
 */
QImage MainWindow::buildDistributionChartImage(const ExpenseStats &stats, const QSize &logicalSize)
{
    constexpr qreal scale = 2.0;
    const QSize pixelSize(static_cast<int>(logicalSize.width() * scale),
                          static_cast<int>(logicalSize.height() * scale));
    QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);

    if (stats.count == 0) {
        return image;
    }

    const double range = stats.max - stats.min;
    const int binCount = (range < 1e-9)
                             ? 1
                             : std::clamp(static_cast<int>(std::ceil(std::log2(stats.count) + 1.0)), 4, 10);

    QVector<int> binCounts(binCount, 0);
    QStringList binLabels;

    if (binCount == 1) {
        binCounts[0] = stats.count;
        binLabels << QString("R %1").arg(stats.min, 0, 'f', 2);
    } else {
        const double binWidth = range / static_cast<double>(binCount);
        for (int i = 0; i < binCount; ++i) {
            const double low = stats.min + i * binWidth;
            const double high = (i == binCount - 1) ? stats.max : (low + binWidth);
            binLabels << QString("R %1–%2").arg(low, 0, 'f', 0).arg(high, 0, 'f', 0);
        }

        for (double val : stats.sortedAmounts) {
            int idx = static_cast<int>((val - stats.min) / binWidth);
            if (idx >= binCount) {
                idx = binCount - 1;
            }
            binCounts[idx]++;
        }
    }

    QBarSet *freqSet = new QBarSet("Transaction Frequency");
    int maxFreq = 0;
    for (int c : std::as_const(binCounts)) {
        *freqSet << c;
        if (c > maxFreq) {
            maxFreq = c;
        }
    }

    QBarSeries *histSeries = new QBarSeries();
    histSeries->append(freqSet);

    QChart *histChart = new QChart();
    histChart->addSeries(histSeries);
    histChart->setTitle("Expense Amount Frequency Distribution");
    histChart->setAnimationOptions(QChart::NoAnimation);
    histChart->legend()->setVisible(false);

    QBarCategoryAxis *histAxisX = new QBarCategoryAxis();
    histAxisX->append(binLabels);
    histAxisX->setTitleText("Amount Range (ZAR)");
    histChart->addAxis(histAxisX, Qt::AlignBottom);
    histSeries->attachAxis(histAxisX);

    QValueAxis *histAxisY = new QValueAxis();
    histAxisY->setLabelFormat("%d");
    histAxisY->setRange(0, std::max(1, maxFreq + 1));
    histAxisY->setTitleText("Number of Transactions");
    histChart->addAxis(histAxisY, Qt::AlignLeft);
    histSeries->attachAxis(histAxisY);

    const QRectF targetLogicalRect(QPointF(0, 0), QSizeF(logicalSize));
    QGraphicsScene scene;
    scene.addItem(histChart); // scene takes ownership of histChart
    histChart->setPos(0, 0);
    histChart->resize(logicalSize);
    histChart->setGeometry(targetLogicalRect);
    if (histChart->layout()) {
        histChart->layout()->invalidate();
        histChart->layout()->activate();
    }
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);

    const QRectF sourceRect = histChart->sceneBoundingRect().united(targetLogicalRect);
    scene.setSceneRect(sourceRect);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    scene.render(&painter,
                 QRectF(0, 0, pixelSize.width(), pixelSize.height()),
                 sourceRect,
                 Qt::KeepAspectRatio);
    painter.end();

    return image;
}

/**
 * @brief Queries selected records from the database and sums their amounts
 *        for rows that satisfy the given filter function.
 */
double MainWindow::calculateSelectedAmountFromDatabase(const ExpenseFilterPredicate &predicate) const
{
    if (!ledgerView || !ledgerView->selectionModel() || !expenseProxyModel || !expenseModel || !db.isOpen()) {
        return 0.0;
    }

    const QModelIndexList selectedRows = ledgerView->selectionModel()->selectedRows();
    if (selectedRows.isEmpty()) {
        return 0.0;
    }

    // Collect unique database IDs from the selected proxy -> source rows
    QList<int> selectedIds;
    selectedIds.reserve(selectedRows.size());

    for (const QModelIndex &proxyIdx : selectedRows) {
        const QModelIndex srcIdx = expenseProxyModel->mapToSource(proxyIdx);
        if (!srcIdx.isValid()) {
            continue;
        }
        const int id = expenseModel->data(expenseModel->index(srcIdx.row(), 0), Qt::EditRole).toInt();
        if (id > 0 && !selectedIds.contains(id)) {
            selectedIds.append(id);
        }
    }

    if (selectedIds.isEmpty()) {
        return 0.0;
    }

    // Build parameterized IN clause against the expenses table
    QStringList placeholders;
    placeholders.reserve(selectedIds.size());
    for (int i = 0; i < selectedIds.size(); ++i) {
        placeholders.append(QString(":id%1").arg(i));
    }

    const QString sql = QString(
                            "SELECT e.id, e.date_val, p.name AS project_name, c.name AS category_name, e.description, e.amount "
                            "FROM expenses e "
                            "LEFT JOIN projects p ON e.project_id = p.id "
                            "LEFT JOIN categories c ON e.category_id = c.id "
                            "WHERE e.id IN (%1)").arg(placeholders.join(", "));

    QSqlQuery query(db);
    query.prepare(sql);
    for (int i = 0; i < selectedIds.size(); ++i) {
        query.bindValue(QString(":id%1").arg(i), selectedIds.at(i));
    }

    if (!query.exec()) {
        return 0.0;
    }

    double filteredTotal = 0.0;
    while (query.next()) {
        const QSqlRecord rec = query.record();
        if (!predicate || predicate(rec)) {
            filteredTotal += rec.value("amount").toDouble();
        }
    }

    return filteredTotal;
}

/**
 * @brief Inserts a new expense record from the Data Entry form into SQLite.
 */
void MainWindow::onAddExpenseClicked()
{
    const QString dateStr = dateEdit->date().toString("yyyy-MM-dd");
    const QString projectName = projectCombo->currentText().trimmed();
    const QString categoryName = categoryCombo->currentText().trimmed();
    const QString description = descriptionEdit->text();
    const double amount = amountSpin->value();

    const int projId = getOrInsertForeignKey("projects", projectName);
    const int catId = getOrInsertForeignKey("categories", categoryName);

    QSqlQuery insertQuery;
    insertQuery.prepare("INSERT INTO expenses (date_val, project_id, category_id, description, amount) "
                        "VALUES (:date, :proj, :cat, :desc, :amt)");
    insertQuery.bindValue(":date", dateStr);
    insertQuery.bindValue(":proj", projId);
    insertQuery.bindValue(":cat", catId);
    insertQuery.bindValue(":desc", description);
    insertQuery.bindValue(":amt", amount);

    if (insertQuery.exec()) {
        if (!projectName.isEmpty() && projectCombo->findText(projectName) == -1) {
            projectCombo->addItem(projectName);
        }
        if (!categoryName.isEmpty() && categoryCombo->findText(categoryName) == -1) {
            categoryCombo->addItem(categoryName);
        }

        expenseModel->select();
        fetchAllModelRows();
        syncFilterControlsWithDatabase(false);
        updateChart();
        descriptionEdit->clear();
        amountSpin->setValue(0.0);
        statusBar()->showMessage("Expense recorded successfully to database.", 3000);
    } else {
        QMessageBox::warning(this, "Database Error", "Failed to insert record: " + insertQuery.lastError().text());
    }
}

/**
 * @brief Aggregates the active filtered slice from ExpenseFilterProxyModel and rebuilds all three dashboard charts.
 */
void MainWindow::updateChart()
{
    if (!expenseProxyModel || !categorySeries || !timeSeries || !barSeries) {
        return;
    }

    // Stop and disable animations before clearing series to avoid dangling
    // animation references inside Qt Charts during rapid rebuilds
    pieChart->setAnimationOptions(QChart::NoAnimation);
    lineChart->setAnimationOptions(QChart::NoAnimation);
    barChart->setAnimationOptions(QChart::NoAnimation);

    const bool isFiltered = expenseProxyModel->isFilteringEnabled();
    pieChart->setTitle(isFiltered ? "Expenses by Category (Filtered)" : "Expenses by Category");
    lineChart->setTitle(isFiltered ? "Cash Flow Over Time (Filtered)" : "Cash Flow Over Time");
    barChart->setTitle(isFiltered ? "Expenses Grouped by Project (Filtered)"
                                  : "Expenses Grouped by Project (Stacked by Category)");

    categorySeries->clear();
    timeSeries->clear();
    barSeries->clear();

    QMap<QString, double> categoryTotals;
    QMap<QDate, double> dailyTotals;
    QSet<QString> projectSet;
    QMap<QString, QMap<QString, double>> categoryProjectValues;
    QMap<QString, double> projectTotals;

    const int rowCount = expenseProxyModel->rowCount();
    for (int row = 0; row < rowCount; ++row) {
        const QString dateStr = expenseProxyModel->data(expenseProxyModel->index(row, 1), Qt::DisplayRole).toString();
        const QString project = expenseProxyModel->data(expenseProxyModel->index(row, 2), Qt::DisplayRole).toString();
        const QString category = expenseProxyModel->data(expenseProxyModel->index(row, 3), Qt::DisplayRole).toString();
        const double amount = expenseProxyModel->data(expenseProxyModel->index(row, 5), Qt::EditRole).toDouble();

        categoryTotals[category] += amount;

        const QDate parsedDate = QDate::fromString(dateStr, "yyyy-MM-dd");
        if (parsedDate.isValid()) {
            dailyTotals[parsedDate] += amount;
        }

        projectSet.insert(project);
        categoryProjectValues[category][project] += amount;
        projectTotals[project] += amount;
    }

    // 1. Pie Chart: Aggregate spending per category
    for (auto it = categoryTotals.constBegin(); it != categoryTotals.constEnd(); ++it) {
        if (QPieSlice *slice = categorySeries->append(it.key(), it.value())) {
            slice->setLabelVisible(true);
            slice->setLabel(QString("%1: R %2").arg(it.key()).arg(it.value(), 0, 'f', 2));
        }
    }

    // 2. Line Chart: Daily spending totals over time
    double maxDailyAmount = 0.0;
    QDateTime minDate;
    QDateTime maxDate;

    for (auto it = dailyTotals.constBegin(); it != dailyTotals.constEnd(); ++it) {
        const QDateTime dt(it.key(), QTime(0, 0));
        const double dailyTotal = it.value();

        if (minDate.isNull() || dt < minDate) minDate = dt;
        if (maxDate.isNull() || dt > maxDate) maxDate = dt;
        if (dailyTotal > maxDailyAmount) maxDailyAmount = dailyTotal;

        timeSeries->append(dt.toMSecsSinceEpoch(), dailyTotal);
    }

    if (!minDate.isNull()) {
        if (minDate == maxDate) {
            minDate = minDate.addDays(-1);
            maxDate = maxDate.addDays(1);
        }
        axisX->setRange(minDate, maxDate);
        axisY->setRange(0.0, maxDailyAmount > 0.0 ? maxDailyAmount * 1.1 : 100.0);
    } else {
        const QDateTime today(QDate::currentDate(), QTime(0, 0));
        axisX->setRange(today.addDays(-1), today.addDays(1));
        axisY->setRange(0.0, 100.0);
    }

    // 3. Stacked Bar Chart: Project totals segmented by category
    QStringList projectNames = projectSet.values();
    std::sort(projectNames.begin(), projectNames.end(), [](const QString &a, const QString &b) {
        return QString::localeAwareCompare(a, b) < 0;
    });

    // Replace categories atomically instead of clear() + append() on an attached axis
    if (!projectNames.isEmpty()) {
        barAxisX->setCategories(projectNames);
    } else {
        barAxisX->setCategories({isFiltered ? "No Matching Records" : "No Projects"});
    }

    double maxBarHeight = 0.0;
    for (double total : std::as_const(projectTotals)) {
        if (total > maxBarHeight) {
            maxBarHeight = total;
        }
    }
    barAxisY->setRange(0.0, maxBarHeight > 0.0 ? maxBarHeight * 1.1 : 100.0);

    for (auto it = categoryProjectValues.constBegin(); it != categoryProjectValues.constEnd(); ++it) {
        QBarSet *set = new QBarSet(it.key());
        for (const QString &projName : std::as_const(projectNames)) {
            *set << it.value().value(projName, 0.0);
        }
        barSeries->append(set);
    }

    updateFilterStatusLabel();
    refreshAnomalyHighlighting();
}

/**
 * @brief Calculates and displays the total amount of selected database records
 *        matching a filter function.
 */
void MainWindow::onCalculateSelectedFilteredAmount()
{
    if (!ledgerView || !ledgerView->selectionModel() || ledgerView->selectionModel()->selectedRows().isEmpty()) {
        QMessageBox::information(this, "No Selection",
                                 "Please select one or more records in the Ledger Reports tab first.");
        return;
    }

    bool ok = false;
    const double minAmount = QInputDialog::getDouble(
        this,
        "Filter Selected Records",
        "Minimum amount filter (R):",
        0.0,
        0.0,
        9999999.99,
        2,
        &ok);

    if (!ok) {
        return;
    }

    // Example filter function: include only selected DB records with amount >= minAmount
    // (You can also check rec.value("category_name"), rec.value("project_name"), etc.)
    ExpenseFilterPredicate filterFn = [minAmount](const QSqlRecord &rec) -> bool {
        return rec.value("amount").toDouble() >= minAmount;
    };

    const double total = calculateSelectedAmountFromDatabase(filterFn);
    const QString formattedTotal = QString::number(total, 'f', 2);

    statusBar()->showMessage(
        QString("Selected Filtered Amount (>= R %1): R %2")
            .arg(QString::number(minAmount, 'f', 2), formattedTotal),
        5000);

    QMessageBox::information(
        this,
        "Selected Filtered Amount",
        QString("Total amount for selected records matching filter (Amount >= R %1):\n\nR %2")
            .arg(QString::number(minAmount, 'f', 2), formattedTotal));
}

/**
 * @brief Purges all records from the database after user confirmation.
 */
void MainWindow::onClearDatabase()
{
    if (QMessageBox::question(this, "Clear Data", "Delete all database records?", QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        QSqlQuery q;
        q.exec("DELETE FROM expenses");
        q.exec("DELETE FROM projects");
        q.exec("DELETE FROM categories");

        expenseModel->select();
        fetchAllModelRows();
        projectCombo->clear();
        categoryCombo->clear();
        syncFilterControlsWithDatabase(true);
        updateChart();
        statusBar()->showMessage("All database records cleared.", 3000);
    }
}

/**
 * @brief Imports expense records from an external CSV/text file into SQLite.
 */
void MainWindow::onOpenFile()
{
    QString fileName = QFileDialog::getOpenFileName(this, "Open File", QDir::homePath(),
                                                    "All Files (*)");
    if (fileName.isEmpty()) return;

    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Error", "Could not open file.");
        return;
    }

    currentFilePath = fileName;

    QTextStream in(&file);
    bool isFirstLine = true;
    db.transaction();

    while (!in.atEnd()) {
        QString line = in.readLine();
        if (isFirstLine) { isFirstLine = false; continue; }

        QStringList fields = line.split(",");
        if (fields.size() >= 5) {
            QString date = fields[0].remove('\"');
            QString proj = fields[1].remove('\"');
            QString cat = fields[2].remove('\"');
            QString desc = fields[3].remove('\"');
            double amt = fields[4].remove('\"').toDouble();

            int projId = getOrInsertForeignKey("projects", proj);
            int catId = getOrInsertForeignKey("categories", cat);

            QSqlQuery iq;
            iq.prepare("INSERT INTO expenses (date_val, project_id, category_id, description, amount) VALUES (?, ?, ?, ?, ?)");
            iq.addBindValue(date); iq.addBindValue(projId); iq.addBindValue(catId); iq.addBindValue(desc); iq.addBindValue(amt);
            iq.exec();
        }
    }
    db.commit();
    file.close();

    reloadLookupCombos();
    expenseModel->select();
    fetchAllModelRows();
    syncFilterControlsWithDatabase(false);
    updateChart();
    statusBar()->showMessage("File imported to database successfully.", 3000);
}

/**
 * @brief Saves database contents directly to the currently tracked file (Ctrl+S).
 */
void MainWindow::onSaveCurrentFile()
{
    if (currentFilePath.isEmpty()) {
        onSaveFile();
        return;
    }

    if (saveDatabaseToFile(currentFilePath)) {
        statusBar()->showMessage("Saved to " + currentFilePath, 3000);
    }
}

/**
 * @brief Prompts for a destination path and exports the database ("Save to File...").
 */
void MainWindow::onSaveFile()
{
    const QString initialDir = currentFilePath.isEmpty()
                                   ? QDir::homePath()
                                   : QFileInfo(currentFilePath).absolutePath();
    const QString currentDateStr = QDate::currentDate().toString("yyyy-MM-dd");
    const QString defaultFileName = QString("Finance_Data_Record_%1.txt").arg(currentDateStr);

    QFileDialog saveDialog(this, "Save Expenses Data");
    saveDialog.setAcceptMode(QFileDialog::AcceptSave);
    saveDialog.setFileMode(QFileDialog::AnyFile);
    saveDialog.setDirectory(initialDir);
    saveDialog.selectFile(defaultFileName);
    saveDialog.setNameFilters({"Textfile (*.txt)"});
    saveDialog.selectNameFilter("Textfile (*.txt)");
    saveDialog.setDefaultSuffix("txt");

    if (saveDialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString fileName = saveDialog.selectedFiles().constFirst();
    if (fileName.isEmpty()) {
        return;
    }

    if (saveDatabaseToFile(fileName)) {
        currentFilePath = fileName;
        statusBar()->showMessage("Data saved to file successfully.", 3000);
    }
}

/**
 * @brief Triggers window shutdown (delegating cleanup to closeEvent).
 */
void MainWindow::onExit()
{
    this->close();
}

/**
 * @brief Deletes all currently selected rows from the Ledger Reports table via proxy-to-source mapping.
 */
void MainWindow::onDeleteSelected()
{
    const QModelIndexList selectedProxyRows = ledgerView->selectionModel()->selectedRows();
    if (selectedProxyRows.isEmpty()) {
        QMessageBox::information(this, "No Selection", "Please select a row in the Ledger Reports tab to delete.");
        return;
    }

    QVector<int> sourceRows;
    sourceRows.reserve(selectedProxyRows.size());
    for (const QModelIndex &proxyIdx : selectedProxyRows) {
        const QModelIndex srcIdx = expenseProxyModel->mapToSource(proxyIdx);
        if (srcIdx.isValid()) {
            sourceRows.append(srcIdx.row());
        }
    }

    std::sort(sourceRows.begin(), sourceRows.end(), std::greater<int>());
    sourceRows.erase(std::unique(sourceRows.begin(), sourceRows.end()), sourceRows.end());

    for (int srcRow : std::as_const(sourceRows)) {
        expenseModel->removeRow(srcRow);
    }

    expenseModel->submitAll();
    expenseModel->select();
    fetchAllModelRows();
    syncFilterControlsWithDatabase(false);
    updateChart();
    statusBar()->showMessage("Record deleted.", 3000);
}

/**
 * @brief Displays basic application version and purpose information.
 */
void MainWindow::onAbout()
{
    QMessageBox::about(this, "About Finance Manager", "<b>Finance Manager (Database Edition)</b><br><br>Qt SQL application for tracking expenses.");
}

/**
 * @brief Prompts the user for a column and sort direction, then re-sorts via ExpenseFilterProxyModel.
 */
void MainWindow::onSortLedger()
{
    QStringList columns = {"Date", "Project/Site", "Category", "Description", "Amount"};
    bool ok = false;
    QString item = QInputDialog::getItem(this, "Sort Ledger", "Select variable to sort by:", columns, 0, false, &ok);

    if (ok && !item.isEmpty()) {
        const int columnIndex = columns.indexOf(item) + 1;
        const QMessageBox::StandardButton reply = QMessageBox::question(
            this, "Sort Order", QString("Sort in Ascending order?"), QMessageBox::Yes | QMessageBox::No);

        expenseProxyModel->sort(columnIndex, (reply == QMessageBox::Yes) ? Qt::AscendingOrder : Qt::DescendingOrder);
    }
}

/**
 * @brief Exports a comprehensive PDF report of the entire database with a Table of Contents,
 *        Total Spending, Ledger Statistics, Statistical Distribution, Anomaly Detection,
 *        all Visual Dashboard graphs, and the complete Ledger Report.
 */
void MainWindow::onPrintDataReport()
{
    fetchAllModelRows();

    if (!expenseModel || expenseModel->rowCount() == 0) {
        QMessageBox::information(this, "Print Data Report",
                                 "The database is currently empty. Add or import expense records before generating a report.");
        return;
    }

    // -------------------------------------------------------------------------
    // 1. Standard Save File Dialog (automatically defaulted to PDF)
    // -------------------------------------------------------------------------
    QFileDialog saveDialog(this, "Save Data Report");
    saveDialog.setAcceptMode(QFileDialog::AcceptSave);
    saveDialog.setFileMode(QFileDialog::AnyFile);
    saveDialog.setDirectory(currentFilePath.isEmpty()
                                ? QDir::homePath()
                                : QFileInfo(currentFilePath).absolutePath());
    saveDialog.selectFile(QString("Finance_Data_Report_%1.pdf")
                              .arg(QDate::currentDate().toString("yyyy-MM-dd")));
    saveDialog.setNameFilters({"Portable Document Format (*.pdf)"});
    saveDialog.selectNameFilter("Portable Document Format (*.pdf)");
    saveDialog.setDefaultSuffix("pdf");

    if (saveDialog.exec() != QDialog::Accepted) {
        return;
    }

    QString filePath = saveDialog.selectedFiles().constFirst();
    if (filePath.isEmpty()) {
        return;
    }
    if (QFileInfo(filePath).suffix().compare("pdf", Qt::CaseInsensitive) != 0) {
        filePath += ".pdf";
    }

    // -------------------------------------------------------------------------
    // 2. Collect Whole-Database Records & Compute Comprehensive Statistics
    // -------------------------------------------------------------------------
    struct ReportRecord {
        QString date;
        QString project;
        QString category;
        QString description;
        double amount = 0.0;
    };

    QVector<ReportRecord> records;
    records.reserve(expenseModel->rowCount());

    QMap<QString, double> categoryTotals;
    QMap<QString, int> categoryCounts;
    QMap<QString, double> projectTotals;
    QMap<QString, int> projectCounts;
    QDate minDate;
    QDate maxDate;

    ExpenseStats stats;
    stats.sortedAmounts.reserve(expenseModel->rowCount());

    for (int row = 0; row < expenseModel->rowCount(); ++row) {
        ReportRecord rec;
        rec.date        = expenseModel->data(expenseModel->index(row, 1), Qt::DisplayRole).toString();
        rec.project     = expenseModel->data(expenseModel->index(row, 2), Qt::DisplayRole).toString();
        rec.category    = expenseModel->data(expenseModel->index(row, 3), Qt::DisplayRole).toString();
        rec.description = expenseModel->data(expenseModel->index(row, 4), Qt::DisplayRole).toString();
        rec.amount      = expenseModel->data(expenseModel->index(row, 5), Qt::EditRole).toDouble();
        records.append(rec);

        stats.sortedAmounts.append(rec.amount);
        stats.sum += rec.amount;

        categoryTotals[rec.category] += rec.amount;
        categoryCounts[rec.category]++;
        projectTotals[rec.project] += rec.amount;
        projectCounts[rec.project]++;

        const QDate d = QDate::fromString(rec.date, "yyyy-MM-dd");
        if (d.isValid()) {
            if (!minDate.isValid() || d < minDate) minDate = d;
            if (!maxDate.isValid() || d > maxDate) maxDate = d;
        }
    }

    std::sort(stats.sortedAmounts.begin(), stats.sortedAmounts.end());
    stats.count  = stats.sortedAmounts.size();
    stats.min    = stats.sortedAmounts.first();
    stats.max    = stats.sortedAmounts.last();
    stats.mean   = stats.sum / static_cast<double>(stats.count);
    stats.q1     = calculatePercentile(stats.sortedAmounts, 0.25);
    stats.median = calculatePercentile(stats.sortedAmounts, 0.50);
    stats.q3     = calculatePercentile(stats.sortedAmounts, 0.75);
    stats.iqr    = stats.q3 - stats.q1;

    double sumSqDiff = 0.0;
    for (double val : std::as_const(stats.sortedAmounts)) {
        const double diff = val - stats.mean;
        sumSqDiff += diff * diff;
    }
    stats.stdDev          = std::sqrt(sumSqDiff / static_cast<double>(stats.count));
    stats.zLowerThreshold = stats.mean - 2.0 * stats.stdDev;
    stats.zUpperThreshold = stats.mean + 2.0 * stats.stdDev;
    stats.iqrUpperFence   = stats.q3 + 1.5 * stats.iqr;

    constexpr double eps = 1e-9;
    auto isOutlier = [&](double val, QString *reasonOut = nullptr) -> bool {
        const bool isZ   = (stats.stdDev > eps) && (std::abs(val - stats.mean) > (2.0 * stats.stdDev + eps));
        const bool isIqr = val > (stats.iqrUpperFence + eps);
        if (reasonOut && (isZ || isIqr)) {
            QStringList reasons;
            if (isZ) {
                const double z = (val - stats.mean) / stats.stdDev;
                reasons << QString("|z| = %1 (> 2σ)").arg(std::abs(z), 0, 'f', 2);
            }
            if (isIqr) {
                reasons << QString("> Q3 + 1.5×IQR (R %1)").arg(stats.iqrUpperFence, 0, 'f', 2);
            }
            *reasonOut = reasons.join("; ");
        }
        return isZ || isIqr;
    };

    struct AnomalyEntry {
        ReportRecord rec;
        QString reason;
    };
    QVector<AnomalyEntry> anomalies;
    for (const ReportRecord &rec : std::as_const(records)) {
        QString reason;
        if (isOutlier(rec.amount, &reason)) {
            stats.outlierCount++;
            anomalies.append({rec, reason});
        }
    }

    QString topCategory = "N/A";
    int maxCatCount = 0;
    for (auto it = categoryCounts.constBegin(); it != categoryCounts.constEnd(); ++it) {
        if (it.value() > maxCatCount) {
            maxCatCount = it.value();
            topCategory = it.key();
        }
    }

    QString topProject = "N/A";
    int maxProjCount = 0;
    for (auto it = projectCounts.constBegin(); it != projectCounts.constEnd(); ++it) {
        if (it.value() > maxProjCount) {
            maxProjCount = it.value();
            topProject = it.key();
        }
    }

    QString skewLabel = "Approximately Symmetric";
    if (stats.stdDev > eps) {
        if (stats.mean > stats.median + 0.25 * stats.stdDev) {
            skewLabel = "Right-Skewed (High-Value Tail)";
        } else if (stats.mean < stats.median - 0.25 * stats.stdDev) {
            skewLabel = "Left-Skewed (Low-Value Tail)";
        }
    }

    // -------------------------------------------------------------------------
    // 3. Capture All Visual Dashboard Graphs (Ensuring Whole-Database Data)
    // -------------------------------------------------------------------------
    const bool wasFiltered = expenseProxyModel && expenseProxyModel->isFilteringEnabled();
    if (wasFiltered) {
        expenseProxyModel->setFilteringEnabled(false);
        updateChart();
    }

    // Step 3: Capture All Visual Dashboard Graphs at proportions matching the UI
    const QSize dashboardChartSize(1000, 460);
    const QSize distChartSize(960, 520);

    const QImage pieImage  = renderChartViewToImage(pieChartView, dashboardChartSize);
    const QImage lineImage = renderChartViewToImage(lineChartView, dashboardChartSize);
    const QImage barImage  = renderChartViewToImage(barChartView, dashboardChartSize);
    const QImage distImage = buildDistributionChartImage(stats, distChartSize);

    if (wasFiltered) {
        expenseProxyModel->setFilteringEnabled(true);
        updateChart();
    }

    // -------------------------------------------------------------------------
    // 4. Configure QPdfWriter & Printable Page Geometry
    // -------------------------------------------------------------------------
    QPdfWriter pdfWriter(filePath);
    pdfWriter.setPageSize(QPageSize(QPageSize::A4));
    pdfWriter.setPageMargins(QMarginsF(15, 15, 15, 15), QPageLayout::Millimeter);
    pdfWriter.setResolution(150);
    pdfWriter.setTitle("Finance Manager - Comprehensive Database Report");
    pdfWriter.setCreator("Finance Manager");

    const qreal pageWidth     = pdfWriter.width();
    const qreal pageHeight    = pdfWriter.height();
    const qreal headerHeight  = 55.0;
    const qreal footerHeight  = 45.0;
    const qreal contentHeight = pageHeight - headerHeight - footerHeight;

    auto fitChartSize = [&](const QSize &logicalSize, qreal maxW, qreal maxH) -> QSize {
        const qreal aspect = static_cast<qreal>(logicalSize.width()) / logicalSize.height();
        qreal w = maxW;
        qreal h = w / aspect;
        if (h > maxH) {
            h = maxH;
            w = h * aspect;
        }
        return QSize(static_cast<int>(std::floor(w)), static_cast<int>(std::floor(h)));
    };

    const qreal maxChartW = pageWidth * 0.94;
    const QSize dashboardDisplay = fitChartSize(dashboardChartSize, maxChartW, contentHeight * 0.72);
    const QSize distDisplay      = fitChartSize(distChartSize, maxChartW, contentHeight * 0.65);

    // -------------------------------------------------------------------------
    // 5. Build HTML Template with TOC Placeholders
    // -------------------------------------------------------------------------

    // -------------------------------------------------------------------------
    // 5. Build HTML Template with TOC Placeholders
    // -------------------------------------------------------------------------
    const QStringList sectionTitles = {
        "1. Executive Summary & Total Spending",
        "2. Ledger Statistics",
        "3. Statistical Distribution",
        "4. Anomaly Detection",
        "5. Visual Dashboard Graphs",
        "6. Complete Ledger Report"
    };

    const QString generatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss");
    const QString dateRangeStr = (minDate.isValid() && maxDate.isValid())
                                     ? QString("%1 to %2").arg(minDate.toString("yyyy-MM-dd"), maxDate.toString("yyyy-MM-dd"))
                                     : "N/A";

    auto buildReportHtml = [&](const QVector<int> &sectionPages) -> QString {
        QString html;
        html += R"(
        <html>
        <head>
        <style>
            body { font-family: 'Segoe UI', Arial, sans-serif; font-size: 9.5pt; color: #222222; }
            h1 { font-size: 20pt; color: #1B365D; margin-bottom: 4px; }
            h2 { font-size: 13pt; color: #1B365D; border-bottom: 1.5px solid #1B365D; padding-bottom: 3px; margin-top: 14px; margin-bottom: 8px; }
            h3 { font-size: 10.5pt; color: #2C5282; margin-top: 10px; margin-bottom: 4px; }
            p  { margin: 4px 0 8px 0; line-height: 1.35; }
            table { width: 100%; border-collapse: collapse; margin-top: 6px; margin-bottom: 12px; }
            th { background-color: #1B365D; color: #FFFFFF; font-weight: bold; text-align: left; padding: 6px 8px; border: 1px solid #1B365D; }
            td { padding: 5px 8px; border: 1px solid #D0D7DE; }
            .alt td { background-color: #F6F8FA; }
            .num { text-align: right; }
            .outlier td { background-color: #FFDCDC; color: #870000; }
            .total-row td { background-color: #EBF1F6; font-weight: bold; border-top: 2px solid #1B365D; }
            .meta { color: #555555; font-size: 9pt; margin-bottom: 16px; }
            .kpi-table td { background-color: #F4F7FA; border: 1px solid #CBD5E1; padding: 8px 10px; }
            .kpi-label { font-size: 8pt; color: #4A5568; text-transform: uppercase; }
            .kpi-val { font-size: 13pt; font-weight: bold; color: #1B365D; }
            .chart-box { text-align: center; margin: 8px 0 14px 0; }
            .toc-table td { border: none; border-bottom: 1px dotted #94A3B8; padding: 7px 4px; font-size: 10.5pt; }
            .page-break { page-break-before: always; }
        </style>
        </head>
        <body>
        )";

        // --- Cover Banner & Table of Contents (Page 1) ---
        html += "<h1>Finance Manager — Database Data Report</h1>";
        html += QString("<p class='meta'><b>Generated:</b> %1 &nbsp;|&nbsp; <b>Date Range:</b> %2 &nbsp;|&nbsp; "
                        "<b>Total Records:</b> %3 &nbsp;|&nbsp; <b>Scope:</b> Complete Database</p>")
                    .arg(generatedAt.toHtmlEscaped(), dateRangeStr.toHtmlEscaped())
                    .arg(stats.count);

        html += "<h2>Table of Contents</h2>";
        html += "<table class='toc-table'>";
        html += "<tr><th style='width:85%;'>Section</th><th class='num' style='width:15%;'>Page</th></tr>";
        for (qsizetype i = 0; i < sectionTitles.size(); ++i) {
            QString pageLabel = QStringLiteral("&mdash;");
            if (i < sectionPages.size()) {
                const int pageNumber = sectionPages.at(i);
                if (pageNumber > 0) {
                    pageLabel = QString::number(pageNumber);
                }
            }
            html += QStringLiteral("<tr><td>%1</td><td class='num'><b>%2</b></td></tr>")
                        .arg(sectionTitles.at(i).toHtmlEscaped(), pageLabel);
        }
        html += QStringLiteral("</table>");

        // --- Section 1: Executive Summary & Total Spending ---
        html += QString("<div class='page-break'></div><h2>%1</h2>").arg(sectionTitles[0].toHtmlEscaped());
        html += "<table class='kpi-table'><tr>";
        html += QString("<td><div class='kpi-label'>Total Spending</div><div class='kpi-val'>R %1</div></td>").arg(stats.sum, 0, 'f', 2);
        html += QString("<td><div class='kpi-label'>Transactions</div><div class='kpi-val'>%1</div></td>").arg(stats.count);
        html += QString("<td><div class='kpi-label'>Projects</div><div class='kpi-val'>%1</div></td>").arg(projectTotals.size());
        html += QString("<td><div class='kpi-label'>Categories</div><div class='kpi-val'>%1</div></td>").arg(categoryTotals.size());
        html += QString("<td><div class='kpi-label'>Flagged Anomalies</div><div class='kpi-val'>%1</div></td>").arg(stats.outlierCount);
        html += "</tr></table>";

        html += "<h3>Spending Breakdown by Category</h3>";
        html += "<table><tr><th>Category</th><th class='num'>Entries</th><th class='num'>Total Spend (ZAR)</th><th class='num'>Share (%)</th></tr>";
        int rowIdx = 0;
        for (auto it = categoryTotals.constBegin(); it != categoryTotals.constEnd(); ++it, ++rowIdx) {
            const double pct = (stats.sum > eps) ? (it.value() / stats.sum * 100.0) : 0.0;
            html += QString("<tr class='%1'><td>%2</td><td class='num'>%3</td><td class='num'>R %4</td><td class='num'>%5%</td></tr>")
                        .arg((rowIdx % 2 == 1) ? "alt" : "")
                        .arg(it.key().toHtmlEscaped())
                        .arg(categoryCounts.value(it.key()))
                        .arg(it.value(), 0, 'f', 2)
                        .arg(pct, 0, 'f', 1);
        }
        html += "</table>";

        html += "<h3>Spending Breakdown by Project / Site</h3>";
        html += "<table><tr><th>Project / Site</th><th class='num'>Entries</th><th class='num'>Total Spend (ZAR)</th><th class='num'>Share (%)</th></tr>";
        rowIdx = 0;
        for (auto it = projectTotals.constBegin(); it != projectTotals.constEnd(); ++it, ++rowIdx) {
            const double pct = (stats.sum > eps) ? (it.value() / stats.sum * 100.0) : 0.0;
            html += QString("<tr class='%1'><td>%2</td><td class='num'>%3</td><td class='num'>R %4</td><td class='num'>%5%</td></tr>")
                        .arg((rowIdx % 2 == 1) ? "alt" : "")
                        .arg(it.key().toHtmlEscaped())
                        .arg(projectCounts.value(it.key()))
                        .arg(it.value(), 0, 'f', 2)
                        .arg(pct, 0, 'f', 1);
        }
        html += "</table>";

        // --- Section 2: Ledger Statistics ---
        html += QString("<div class='page-break'></div><h2>%1</h2>").arg(sectionTitles[1].toHtmlEscaped());
        html += "<table><tr><th style='width:55%;'>Metric</th><th class='num' style='width:45%;'>Value</th></tr>";
        auto addStatRow = [&](const QString &label, const QString &val, bool alt) {
            html += QString("<tr class='%1'><td>%2</td><td class='num'>%3</td></tr>")
            .arg(alt ? "alt" : "", label.toHtmlEscaped(), val.toHtmlEscaped());
        };
        addStatRow("Total Records Analyzed", QString::number(stats.count), false);
        addStatRow("Total Spend", QString("R %1").arg(stats.sum, 0, 'f', 2), true);
        addStatRow("Mean (μ)", QString("R %1").arg(stats.mean, 0, 'f', 2), false);
        addStatRow("Median (Q2)", QString("R %1").arg(stats.median, 0, 'f', 2), true);
        addStatRow("Standard Deviation (σ)", QString("R %1").arg(stats.stdDev, 0, 'f', 2), false);
        addStatRow("First Quartile (Q1)", QString("R %1").arg(stats.q1, 0, 'f', 2), true);
        addStatRow("Third Quartile (Q3)", QString("R %1").arg(stats.q3, 0, 'f', 2), false);
        addStatRow("Interquartile Range (IQR)", QString("R %1").arg(stats.iqr, 0, 'f', 2), true);
        addStatRow("Minimum Expense", QString("R %1").arg(stats.min, 0, 'f', 2), false);
        addStatRow("Maximum Expense", QString("R %1").arg(stats.max, 0, 'f', 2), true);
        addStatRow("Most Frequent Category", QString("%1 (%2 entries)").arg(topCategory).arg(maxCatCount), false);
        addStatRow("Most Frequent Project", QString("%1 (%2 entries)").arg(topProject).arg(maxProjCount), true);
        html += "</table>";

        // --- Section 3: Statistical Distribution ---
        html += QString("<div class='page-break'></div><h2>%1</h2>").arg(sectionTitles[2].toHtmlEscaped());
        html += QString("<p><b>Distribution Profile:</b> %1 &nbsp;|&nbsp; "
                        "<b>Mean (μ):</b> R %2 &nbsp;|&nbsp; <b>Median:</b> R %3 &nbsp;|&nbsp; "
                        "<b>Std Dev (σ):</b> R %4 &nbsp;|&nbsp; <b>IQR:</b> R %5</p>")
                    .arg(skewLabel.toHtmlEscaped())
                    .arg(stats.mean, 0, 'f', 2)
                    .arg(stats.median, 0, 'f', 2)
                    .arg(stats.stdDev, 0, 'f', 2)
                    .arg(stats.iqr, 0, 'f', 2);
        html += QString("<div class='chart-box'><img src='report://dist' width='%1' height='%2' /></div>")
                    .arg(distDisplay.width())
                    .arg(distDisplay.height());

        // --- Section 4: Anomaly Detection ---
        html += QString("<div class='page-break'></div><h2>%1</h2>").arg(sectionTitles[3].toHtmlEscaped());
        html += QString("<p><b>Detection Rules:</b> Z-Score |x − μ| &gt; 2σ (outside R %1 – R %2) "
                        "<b>OR</b> Tukey Upper Fence x &gt; Q3 + 1.5×IQR (above R %3).<br>"
                        "<b>Flagged Outliers:</b> %4 of %5 records (%6%).</p>")
                    .arg(std::max(0.0, stats.zLowerThreshold), 0, 'f', 2)
                    .arg(stats.zUpperThreshold, 0, 'f', 2)
                    .arg(stats.iqrUpperFence, 0, 'f', 2)
                    .arg(stats.outlierCount)
                    .arg(stats.count)
                    .arg(stats.count > 0 ? (100.0 * stats.outlierCount / stats.count) : 0.0, 0, 'f', 1);

        if (anomalies.isEmpty()) {
            html += "<p>No anomalous transactions were detected under the active statistical thresholds.</p>";
        } else {
            html += "<table><thead><tr><th>Date</th><th>Project / Site</th><th>Category</th><th>Description</th>"
                    "<th class='num'>Amount</th><th>Trigger Reason</th></tr></thead><tbody>";
            for (const AnomalyEntry &a : std::as_const(anomalies)) {
                html += QString("<tr class='outlier'><td>%1</td><td>%2</td><td>%3</td><td>%4</td>"
                                "<td class='num'>R %5</td><td>%6</td></tr>")
                            .arg(a.rec.date.toHtmlEscaped(),
                                 a.rec.project.toHtmlEscaped(),
                                 a.rec.category.toHtmlEscaped(),
                                 a.rec.description.toHtmlEscaped())
                            .arg(a.rec.amount, 0, 'f', 2)
                            .arg(a.reason.toHtmlEscaped());
            }
            html += "</tbody></table>";
        }

        // --- Section 5: Visual Dashboard Graphs ---
        html += QString("<div class='page-break'></div><h2>%1</h2>").arg(sectionTitles[4].toHtmlEscaped());
        html += "<h3>5.1 Expenses by Category (Pie Chart)</h3>";
        html += QString("<div class='chart-box'><img src='report://pie' width='%1' height='%2' /></div>")
                    .arg(dashboardDisplay.width())
                    .arg(dashboardDisplay.height());

        html += "<div class='page-break'></div>";
        html += "<h3>5.2 Cash Flow Over Time (Line Chart)</h3>";
        html += QString("<div class='chart-box'><img src='report://line' width='%1' height='%2' /></div>")
                    .arg(dashboardDisplay.width())
                    .arg(dashboardDisplay.height());

        html += "<div class='page-break'></div>";
        html += "<h3>5.3 Expenses Grouped by Project &amp; Category (Stacked Bar Chart)</h3>";
        html += QString("<div class='chart-box'><img src='report://bar' width='%1' height='%2' /></div>")
                    .arg(dashboardDisplay.width())
                    .arg(dashboardDisplay.height());

        // --- Section 6: Complete Ledger Report ---
        html += QString("<div class='page-break'></div><h2>%1</h2>").arg(sectionTitles[5].toHtmlEscaped());
        html += "<table><thead><tr><th>Date</th><th>Project / Site</th><th>Category</th><th>Description</th>"
                "<th class='num'>Amount (ZAR)</th></tr></thead><tbody>";
        for (int i = 0; i < records.size(); ++i) {
            const ReportRecord &r = records[i];
            const bool flagged = isOutlier(r.amount);
            const QString rowClass = flagged ? "outlier" : ((i % 2 == 1) ? "alt" : "");
            html += QString("<tr class='%1'><td>%2</td><td>%3</td><td>%4</td><td>%5</td><td class='num'>R %6</td></tr>")
                        .arg(rowClass,
                             r.date.toHtmlEscaped(),
                             r.project.toHtmlEscaped(),
                             r.category.toHtmlEscaped(),
                             r.description.toHtmlEscaped())
                        .arg(r.amount, 0, 'f', 2);
        }
        html += QString("<tr class='total-row'><td colspan='4'>Grand Total (%1 records)</td><td class='num'>R %2</td></tr>")
                    .arg(stats.count)
                    .arg(stats.sum, 0, 'f', 2);
        html += "</tbody></table></body></html>";
        return html;
    };

    // -------------------------------------------------------------------------
    // 6. Pass 1: Measure Exact Page Number for Every Section Heading
    // -------------------------------------------------------------------------
    auto configureDocument = [&](QTextDocument &doc, const QString &htmlContent) {
        doc.documentLayout()->setPaintDevice(&pdfWriter);
        doc.setDocumentMargin(0.0);
        doc.addResource(QTextDocument::ImageResource, QUrl("report://pie"), pieImage);
        doc.addResource(QTextDocument::ImageResource, QUrl("report://line"), lineImage);
        doc.addResource(QTextDocument::ImageResource, QUrl("report://bar"), barImage);
        doc.addResource(QTextDocument::ImageResource, QUrl("report://dist"), distImage);
        doc.setHtml(htmlContent);
        doc.setPageSize(QSizeF(pageWidth, contentHeight));
    };

    QTextDocument measureDoc;
    configureDocument(measureDoc, buildReportHtml(QVector<int>(sectionTitles.size(), 0)));

    QVector<int> resolvedPages(sectionTitles.size(), 0);
    for (QTextBlock blk = measureDoc.begin(); blk.isValid(); blk = blk.next()) {
        const QString text = blk.text().trimmed();
        const int secIdx = sectionTitles.indexOf(text);
        if (secIdx != -1) {
            const qreal topY = measureDoc.documentLayout()->blockBoundingRect(blk).top();
            const int pageNum = static_cast<int>(std::floor((topY + 1.0) / contentHeight)) + 1;
            // Ignore the TOC entry on page 1; record the actual section heading page
            if (pageNum > 1 && resolvedPages[secIdx] == 0) {
                resolvedPages[secIdx] = pageNum;
            }
        }
    }

    // -------------------------------------------------------------------------
    // 7. Pass 2: Render Final Paginated PDF with Headers & Page Numbers
    // -------------------------------------------------------------------------
    QTextDocument finalDoc;
    configureDocument(finalDoc, buildReportHtml(resolvedPages));

    QPainter painter(&pdfWriter);
    if (!painter.isActive()) {
        QMessageBox::warning(this, "Export Error", "Could not initialize PDF writer for:\n" + filePath);
        return;
    }

    const int totalPages = finalDoc.pageCount();
    const QFont hfFont("Segoe UI", 8);

    for (int page = 0; page < totalPages; ++page) {
        if (page > 0) {
            pdfWriter.newPage();
        }

        // Running Header
        painter.save();
        painter.setFont(hfFont);
        painter.setPen(QColor(100, 116, 139));
        painter.drawText(QRectF(0, 0, pageWidth, headerHeight - 12),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         "Finance Manager — Comprehensive Database Report");
        painter.drawText(QRectF(0, 0, pageWidth, headerHeight - 12),
                         Qt::AlignRight | Qt::AlignVCenter,
                         dateRangeStr);
        painter.setPen(QPen(QColor(203, 213, 225), 1.0));
        painter.drawLine(QPointF(0, headerHeight - 8), QPointF(pageWidth, headerHeight - 8));
        painter.restore();

        // Main Page Content
        painter.save();
        painter.translate(0, headerHeight - page * contentHeight);
        const QRectF clipRect(0, page * contentHeight, pageWidth, contentHeight);
        finalDoc.drawContents(&painter, clipRect);
        painter.restore();

        // Running Footer
        painter.save();
        painter.setFont(hfFont);
        painter.setPen(QPen(QColor(203, 213, 225), 1.0));
        painter.drawLine(QPointF(0, pageHeight - footerHeight + 6), QPointF(pageWidth, pageHeight - footerHeight + 6));
        painter.setPen(QColor(100, 116, 139));
        painter.drawText(QRectF(0, pageHeight - footerHeight + 10, pageWidth, footerHeight - 10),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         "Generated " + generatedAt);
        painter.drawText(QRectF(0, pageHeight - footerHeight + 10, pageWidth, footerHeight - 10),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString("Page %1 of %2").arg(page + 1).arg(totalPages));
        painter.restore();
    }

    painter.end();

    statusBar()->showMessage("PDF data report saved to " + filePath, 5000);
    QMessageBox::information(this, "Print Data Report",
                             QString("Data report exported successfully (%1 pages):\n\n%2")
                                 .arg(totalPages)
                                 .arg(filePath));
}

/**
 * @brief Switches to the Ledger tab and toggles visibility of the Find & Replace bar.
 */
void MainWindow::onToggleFindReplace()
{
    mainTabWidget->setCurrentIndex(1);
    bool isVisible = findReplaceWidget->isVisible();
    findReplaceWidget->setVisible(!isVisible);

    if (!isVisible) {
        findInput->setFocus();
        findInput->selectAll();
    } else {
        ledgerView->clearSelection();
    }
}

/**
 * @brief Searches all visible proxy ledger cells for case-insensitive matches to findInput.
 */
void MainWindow::performSearch()
{
    currentMatches.clear();
    currentMatchIndex = -1;
    ledgerView->clearSelection();

    const QString targetText = findInput->text();
    if (targetText.isEmpty() || !expenseProxyModel) {
        return;
    }

    for (int row = 0; row < expenseProxyModel->rowCount(); ++row) {
        for (int col = 1; col < expenseProxyModel->columnCount(); ++col) {
            const QModelIndex proxyIdx = expenseProxyModel->index(row, col);
            if (expenseProxyModel->data(proxyIdx).toString().contains(targetText, Qt::CaseInsensitive)) {
                currentMatches.append(proxyIdx);
            }
        }
    }

    if (!currentMatches.isEmpty()) {
        currentMatchIndex = 0;
        highlightCurrentMatch();
    }
}

/**
 * @brief Focuses and scrolls the ledger view to the currently active search match.
 */
void MainWindow::highlightCurrentMatch()
{
    if (currentMatches.isEmpty() || currentMatchIndex < 0 || currentMatchIndex >= currentMatches.size()) return;
    const QModelIndex index = currentMatches.at(currentMatchIndex);
    ledgerView->setCurrentIndex(index);
    ledgerView->scrollTo(index);
}

/**
 * @brief Advances the active search highlight to the next match (wrapping around).
 */
void MainWindow::onFindNext()
{
    if (currentMatches.isEmpty()) return;
    currentMatchIndex = (currentMatchIndex + 1) % currentMatches.size();
    highlightCurrentMatch();
}

/**
 * @brief Moves the active search highlight to the previous match (wrapping around).
 */
void MainWindow::onFindPrevious()
{
    if (currentMatches.isEmpty()) return;
    currentMatchIndex = (currentMatchIndex - 1 < 0) ? currentMatches.size() - 1 : currentMatchIndex - 1;
    highlightCurrentMatch();
}

/**
 * @brief Highlights every cell in currentMatches simultaneously in the table view.
 */
void MainWindow::onSelectAllMatches()
{
    ledgerView->clearSelection();
    for (const QModelIndex &index : std::as_const(currentMatches)) {
        ledgerView->selectionModel()->select(index, QItemSelectionModel::Select);
    }
}

/**
 * @brief Replaces the matched substring inside the currently highlighted visible cell.
 */
void MainWindow::onReplace()
{
    if (currentMatches.isEmpty() || currentMatchIndex < 0 || currentMatchIndex >= currentMatches.size()) return;

    const QModelIndex proxyIdx = currentMatches.at(currentMatchIndex);
    QString currentText = expenseProxyModel->data(proxyIdx).toString();
    currentText.replace(findInput->text(), replaceInput->text(), Qt::CaseInsensitive);

    expenseProxyModel->setData(proxyIdx, currentText);
    expenseModel->submitAll();
    syncFilterControlsWithDatabase(false);
    updateChart();
    performSearch();
}

/**
 * @brief Replaces the current match and immediately advances to the next match.
 */
void MainWindow::onReplaceAndFind()
{
    onReplace();
    onFindNext();
}

/**
 * @brief Replaces all visible occurrences of findInput with replaceInput across the filtered ledger.
 */
void MainWindow::onReplaceAll()
{
    const QString targetText = findInput->text();
    if (targetText.isEmpty() || !expenseProxyModel) return;

    // Snapshot matching source indices so mid-loop filter changes do not skip rows
    QList<QPersistentModelIndex> matchedSourceIndices;
    for (int row = 0; row < expenseProxyModel->rowCount(); ++row) {
        for (int col = 1; col < expenseProxyModel->columnCount(); ++col) {
            const QModelIndex proxyIdx = expenseProxyModel->index(row, col);
            if (expenseProxyModel->data(proxyIdx).toString().contains(targetText, Qt::CaseInsensitive)) {
                matchedSourceIndices.append(QPersistentModelIndex(expenseProxyModel->mapToSource(proxyIdx)));
            }
        }
    }

    int replacedCount = 0;
    for (const QPersistentModelIndex &srcIdx : std::as_const(matchedSourceIndices)) {
        if (!srcIdx.isValid()) {
            continue;
        }
        QString text = expenseModel->data(srcIdx).toString();
        text.replace(targetText, replaceInput->text(), Qt::CaseInsensitive);
        if (expenseModel->setData(srcIdx, text)) {
            replacedCount++;
        }
    }

    if (replacedCount > 0) {
        expenseModel->submitAll();
        syncFilterControlsWithDatabase(false);
        updateChart();
        statusBar()->showMessage(QString("Successfully replaced %1 occurrence(s).").arg(replacedCount), 5000);
        performSearch();
    }
}

/**
 * @brief Opens a modal drill-down pie chart showing project spending within a clicked category (respecting active filters).
 */
void MainWindow::onPieSliceClicked(QPieSlice *slice)
{
    const QString category = slice->label().section(':', 0, 0).trimmed();

    QMap<QString, double> projectTotals;
    for (int row = 0; row < expenseProxyModel->rowCount(); ++row) {
        const QString rowCat = expenseProxyModel->data(expenseProxyModel->index(row, 3), Qt::DisplayRole).toString();
        if (rowCat == category) {
            const QString rowProj = expenseProxyModel->data(expenseProxyModel->index(row, 2), Qt::DisplayRole).toString();
            const double amount = expenseProxyModel->data(expenseProxyModel->index(row, 5), Qt::EditRole).toDouble();
            projectTotals[rowProj] += amount;
        }
    }

    QDialog *dialog = new QDialog(this);
    dialog->setWindowTitle(category + " - Project Breakdown");
    dialog->resize(500, 400);

    QPieSeries *projectSeries = new QPieSeries();
    for (auto it = projectTotals.constBegin(); it != projectTotals.constEnd(); ++it) {
        QPieSlice *pSlice = projectSeries->append(it.key(), it.value());
        pSlice->setLabelVisible(true);
        pSlice->setLabel(QString("%1: R %2").arg(it.key()).arg(it.value(), 0, 'f', 2));
    }

    QChart *projectChart = new QChart();
    projectChart->addSeries(projectSeries);
    projectChart->setTitle(expenseProxyModel->isFilteringEnabled()
                               ? QString("Budget Distribution for '%1' (Filtered)").arg(category)
                               : QString("Budget Distribution for '%1'").arg(category));
    projectChart->legend()->setAlignment(Qt::AlignBottom);

    QChartView *pChartView = new QChartView(projectChart);
    pChartView->setRenderHint(QPainter::Antialiasing);

    QVBoxLayout *layout = new QVBoxLayout(dialog);
    layout->addWidget(pChartView);

    QPushButton *closeBtn = new QPushButton("Close");
    connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::accept);
    layout->addWidget(closeBtn, 0, Qt::AlignRight);

    dialog->exec();
    delete dialog;
}

/**
 * @brief Calculates the grand total of all visible expenses (respecting active filters).
 */
void MainWindow::onCalculateTotalSpending()
{
    double total = 0.0;
    for (int row = 0; row < expenseProxyModel->rowCount(); ++row) {
        total += expenseProxyModel->data(expenseProxyModel->index(row, 5), Qt::EditRole).toDouble();
    }

    const QString formattedTotal = QString::number(total, 'f', 2);
    const QString scope = expenseProxyModel->isFilteringEnabled() ? "filtered records" : "all records";
    statusBar()->showMessage("Total Spending (" + scope + "): R " + formattedTotal, 5000);
    QMessageBox::information(this, "Total Spending",
                             QString("The total spending for %1 is:\n\nR %2").arg(scope, formattedTotal));
}

/**
 * @brief Computes expanded descriptive and distributional ledger statistics for the active view.
 */
void MainWindow::onGenerateStats()
{
    const ExpenseStats stats = computeExpenseStats();
    if (stats.count == 0) {
        QMessageBox::information(this, "Ledger Statistics", "No matching records to analyze.");
        return;
    }

    QMap<QString, int> categoryCounts;
    QMap<QString, int> projectCounts;
    for (int row = 0; row < expenseProxyModel->rowCount(); ++row) {
        projectCounts[expenseProxyModel->data(expenseProxyModel->index(row, 2), Qt::DisplayRole).toString()]++;
        categoryCounts[expenseProxyModel->data(expenseProxyModel->index(row, 3), Qt::DisplayRole).toString()]++;
    }

    QString topCategory = "N/A";
    int maxCatCount = 0;
    for (auto it = categoryCounts.constBegin(); it != categoryCounts.constEnd(); ++it) {
        if (it.value() > maxCatCount) {
            maxCatCount = it.value();
            topCategory = it.key();
        }
    }

    QString topProject = "N/A";
    int maxProjCount = 0;
    for (auto it = projectCounts.constBegin(); it != projectCounts.constEnd(); ++it) {
        if (it.value() > maxProjCount) {
            maxProjCount = it.value();
            topProject = it.key();
        }
    }

    const QString heading = expenseProxyModel->isFilteringEnabled()
                                ? "<h3>Ledger Statistical Summary (Filtered Slice)</h3>"
                                : "<h3>Ledger Statistical Summary</h3>";

    QString statsMessage = heading + QString(
                                         "<b>Total Records Analyzed:</b> %1<br>"
                                         "<b>Total Spend:</b> R %2<br><br>"
                                         "<b>Mean (μ):</b> R %3<br>"
                                         "<b>Median (Q2):</b> R %4<br>"
                                         "<b>Standard Deviation (σ):</b> R %5<br>"
                                         "<b>Quartiles (Q1 / Q3):</b> R %6 / R %7<br>"
                                         "<b>Interquartile Range (IQR):</b> R %8<br>"
                                         "<b>Lowest / Highest Expense:</b> R %9 / R %10<br><br>"
                                         "<b>Outlier Upper Bounds:</b> R %11 (μ + 2σ) | R %12 (Q3 + 1.5×IQR)<br>"
                                         "<b>Flagged Anomalies:</b> %13 record(s)<br><br>"
                                         "<b>Most Frequent Category:</b> %14 (%15 entries)<br>"
                                         "<b>Most Frequent Project:</b> %16 (%17 entries)")
                                         .arg(stats.count)
                                         .arg(stats.sum, 0, 'f', 2)
                                         .arg(stats.mean, 0, 'f', 2)
                                         .arg(stats.median, 0, 'f', 2)
                                         .arg(stats.stdDev, 0, 'f', 2)
                                         .arg(stats.q1, 0, 'f', 2)
                                         .arg(stats.q3, 0, 'f', 2)
                                         .arg(stats.iqr, 0, 'f', 2)
                                         .arg(stats.min, 0, 'f', 2)
                                         .arg(stats.max, 0, 'f', 2)
                                         .arg(stats.zUpperThreshold, 0, 'f', 2)
                                         .arg(stats.iqrUpperFence, 0, 'f', 2)
                                         .arg(stats.outlierCount)
                                         .arg(topCategory).arg(maxCatCount)
                                         .arg(topProject).arg(maxProjCount);

    QMessageBox::information(this, "Ledger Statistics", statsMessage);
}

/**
 * @brief Displays a dedicated Statistical Distribution dialog with a frequency histogram.
 */
void MainWindow::onShowStatisticalDistribution()
{
    const ExpenseStats stats = computeExpenseStats();
    if (stats.count == 0) {
        QMessageBox::information(this, "Statistical Distribution", "No matching records to analyze.");
        return;
    }

    QDialog *dialog = new QDialog(this);
    dialog->setWindowTitle(expenseProxyModel->isFilteringEnabled()
                               ? "Statistical Distribution Analysis (Filtered Slice)"
                               : "Statistical Distribution Analysis");
    dialog->resize(720, 520);

    QVBoxLayout *layout = new QVBoxLayout(dialog);

    QString skewLabel = "Approximately Symmetric";
    if (stats.stdDev > 1e-9) {
        if (stats.mean > stats.median + 0.25 * stats.stdDev) {
            skewLabel = "Right-Skewed (High-Value Tail)";
        } else if (stats.mean < stats.median - 0.25 * stats.stdDev) {
            skewLabel = "Left-Skewed (Low-Value Tail)";
        }
    }

    QLabel *summaryLabel = new QLabel(QString(
                                          "<b>Distribution Profile (%1 records):</b> %2<br>"
                                          "<b>Mean (μ):</b> R %3 &nbsp;|&nbsp; <b>Median:</b> R %4 &nbsp;|&nbsp; <b>Std Dev (σ):</b> R %5<br>"
                                          "<b>Q1:</b> R %6 &nbsp;|&nbsp; <b>Q3:</b> R %7 &nbsp;|&nbsp; <b>IQR:</b> R %8 &nbsp;|&nbsp; "
                                          "<b>Outliers Detected:</b> %9")
                                          .arg(stats.count)
                                          .arg(skewLabel)
                                          .arg(stats.mean, 0, 'f', 2)
                                          .arg(stats.median, 0, 'f', 2)
                                          .arg(stats.stdDev, 0, 'f', 2)
                                          .arg(stats.q1, 0, 'f', 2)
                                          .arg(stats.q3, 0, 'f', 2)
                                          .arg(stats.iqr, 0, 'f', 2)
                                          .arg(stats.outlierCount));
    summaryLabel->setWordWrap(true);
    layout->addWidget(summaryLabel);

    const double range = stats.max - stats.min;
    const int binCount = (range < 1e-9)
                             ? 1
                             : std::clamp(static_cast<int>(std::ceil(std::log2(stats.count) + 1.0)), 4, 10);

    QVector<int> binCounts(binCount, 0);
    QStringList binLabels;

    if (binCount == 1) {
        binCounts[0] = stats.count;
        binLabels << QString("R %1").arg(stats.min, 0, 'f', 2);
    } else {
        const double binWidth = range / static_cast<double>(binCount);
        for (int i = 0; i < binCount; ++i) {
            const double low = stats.min + i * binWidth;
            const double high = (i == binCount - 1) ? stats.max : (low + binWidth);
            binLabels << QString("R %1–%2").arg(low, 0, 'f', 0).arg(high, 0, 'f', 0);
        }

        for (double val : stats.sortedAmounts) {
            int idx = static_cast<int>((val - stats.min) / binWidth);
            if (idx >= binCount) {
                idx = binCount - 1;
            }
            binCounts[idx]++;
        }
    }

    QBarSet *freqSet = new QBarSet("Transaction Frequency");
    int maxFreq = 0;
    for (int c : std::as_const(binCounts)) {
        *freqSet << c;
        if (c > maxFreq) maxFreq = c;
    }

    QBarSeries *histSeries = new QBarSeries();
    histSeries->append(freqSet);

    QChart *histChart = new QChart();
    histChart->addSeries(histSeries);
    histChart->setTitle(expenseProxyModel->isFilteringEnabled()
                            ? "Expense Amount Frequency Distribution (Filtered)"
                            : "Expense Amount Frequency Distribution");
    histChart->setAnimationOptions(QChart::SeriesAnimations);
    histChart->legend()->setVisible(false);

    QBarCategoryAxis *histAxisX = new QBarCategoryAxis();
    histAxisX->append(binLabels);
    histAxisX->setTitleText("Amount Range (ZAR)");
    histChart->addAxis(histAxisX, Qt::AlignBottom);
    histSeries->attachAxis(histAxisX);

    QValueAxis *histAxisY = new QValueAxis();
    histAxisY->setLabelFormat("%d");
    histAxisY->setRange(0, std::max(1, maxFreq + 1));
    histAxisY->setTitleText("Number of Transactions");
    histChart->addAxis(histAxisY, Qt::AlignLeft);
    histSeries->attachAxis(histAxisY);

    QChartView *histChartView = new QChartView(histChart);
    histChartView->setRenderHint(QPainter::Antialiasing);
    layout->addWidget(histChartView);

    QPushButton *closeBtn = new QPushButton("Close");
    connect(closeBtn, &QPushButton::clicked, dialog, &QDialog::accept);
    layout->addWidget(closeBtn, 0, Qt::AlignRight);

    dialog->exec();
    delete dialog;
}

/**
 * @brief Toggles statistical outlier highlighting in the Ledger Reports table.
 */
void MainWindow::onToggleAnomalyDetection(bool checked)
{
    if (!checked) {
        expenseModel->setAnomalyThresholds(false, 0.0, 0.0, 0.0, false);
        statusBar()->showMessage("Anomaly highlighting cleared.", 3000);
        return;
    }

    const ExpenseStats stats = computeExpenseStats();
    if (stats.count == 0) {
        QMessageBox::information(this, "Anomaly Detection", "No matching records to analyze.");
        anomalyDetectionAction->setChecked(false);
        return;
    }

    expenseModel->setAnomalyThresholds(true, stats.mean, stats.stdDev, stats.iqrUpperFence, true);
    mainTabWidget->setCurrentIndex(1);

    const QString summary = QString(
                                "<h3>Anomaly Detection Active</h3>"
                                "<b>Records Scanned:</b> %1<br>"
                                "<b>Flagged Outliers:</b> %2<br><br>"
                                "<b>Active Rules:</b><br>"
                                "• Z-Score: |x − μ| &gt; 2σ (Outside R %3 – R %4)<br>"
                                "• Tukey Fence: x &gt; Q3 + 1.5×IQR (Above R %5)<br><br>"
                                "Anomalous rows are highlighted in red in the Ledger Reports table. "
                                "Hover over a highlighted row for details.")
                                .arg(stats.count)
                                .arg(stats.outlierCount)
                                .arg(std::max(0.0, stats.zLowerThreshold), 0, 'f', 2)
                                .arg(stats.zUpperThreshold, 0, 'f', 2)
                                .arg(stats.iqrUpperFence, 0, 'f', 2);

    statusBar()->showMessage(QString("Anomaly Detection active: %1 outlier(s) highlighted.").arg(stats.outlierCount), 5000);
    QMessageBox::information(this, "Anomaly Detection", summary);
}

/**
 * @brief Switches the visible chart in the Visual Dashboard tab.
 */
void MainWindow::onChartTypeChanged(int index)
{
    chartStack->setCurrentIndex(index);
}

void ExpenseTableModel::setAnomalyThresholds(bool enabled, double mean, double stdDev, double iqrUpperFence, bool valid)
{
    highlightAnomalies = enabled;
    statMean = mean;
    statStdDev = stdDev;
    statIqrUpperFence = iqrUpperFence;
    hasValidStats = valid;

    if (rowCount() > 0 && columnCount() > 0) {
        emit dataChanged(index(0, 0),
                         index(rowCount() - 1, columnCount() - 1),
                         {Qt::BackgroundRole, Qt::ForegroundRole, Qt::ToolTipRole});
    }
}

bool ExpenseTableModel::isAmountOutlier(double amount) const
{
    if (!hasValidStats) {
        return false;
    }
    constexpr double eps = 1e-9;
    const bool isZOutlier = (statStdDev > eps) && (std::abs(amount - statMean) > (2.0 * statStdDev + eps));
    const bool isIqrOutlier = amount > (statIqrUpperFence + eps);
    return isZOutlier || isIqrOutlier;
}

QVariant ExpenseTableModel::data(const QModelIndex &index, int role) const
{
    if (highlightAnomalies && hasValidStats && index.isValid() &&
        (role == Qt::BackgroundRole || role == Qt::ForegroundRole || role == Qt::ToolTipRole)) {
        bool ok = false;
        const QModelIndex amountIdx = this->index(index.row(), 5);
        const double amount = QSqlRelationalTableModel::data(amountIdx, Qt::EditRole).toDouble(&ok);

        if (ok && isAmountOutlier(amount)) {
            if (role == Qt::BackgroundRole) {
                return QBrush(QColor(255, 220, 220));
            }
            if (role == Qt::ForegroundRole) {
                return QBrush(QColor(135, 0, 0));
            }
            if (role == Qt::ToolTipRole) {
                constexpr double eps = 1e-9;
                const bool isZOutlier = (statStdDev > eps) && (std::abs(amount - statMean) > (2.0 * statStdDev + eps));
                const bool isIqrOutlier = amount > (statIqrUpperFence + eps);

                QStringList reasons;
                if (isZOutlier) {
                    const double zScore = (amount - statMean) / statStdDev;
                    reasons << QString("|z| = %1 (> 2σ)").arg(std::abs(zScore), 0, 'f', 2);
                }
                if (isIqrOutlier) {
                    reasons << QString("Exceeds Q3 + 1.5×IQR (R %1)").arg(statIqrUpperFence, 0, 'f', 2);
                }
                return QString("Outlier Transaction: %1").arg(reasons.join(" & "));
            }
        }
    }
    return QSqlRelationalTableModel::data(index, role);
}

bool ExpenseTableModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role == Qt::EditRole) {
        if (index.column() == 5) {
            bool ok = false;
            const double amount = value.toDouble(&ok);
            if (!ok || amount < 0.0) {
                return false;
            }
        } else if (index.column() == 2 || index.column() == 3 || index.column() == 4) {
            if (value.toString().trimmed().isEmpty()) {
                return false;
            }
        }
    }
    return QSqlRelationalTableModel::setData(index, value, role);
}

void ExpenseFilterProxyModel::setFilteringEnabled(bool enabled)
{
    if (m_filteringEnabled == enabled) {
        return;
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    m_filteringEnabled = enabled;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#elif QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    beginFilterChange();
    m_filteringEnabled = enabled;
    invalidateRowsFilter();
#else
    m_filteringEnabled = enabled;
    invalidateFilter();
#endif
}

bool ExpenseFilterProxyModel::isFilteringEnabled() const
{
    return m_filteringEnabled;
}

void ExpenseFilterProxyModel::setFilterCriteria(bool useDateRange,
                                                const QDate &startDate,
                                                const QDate &endDate,
                                                bool filterProjects,
                                                const QSet<QString> &selectedProjects,
                                                bool filterCategories,
                                                const QSet<QString> &selectedCategories,
                                                double minAmount,
                                                double maxAmount,
                                                const QString &keyword)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    if (m_filteringEnabled) {
        beginFilterChange();
    }
#endif

    m_useDateRange = useDateRange;
    m_startDate = startDate;
    m_endDate = endDate;
    m_filterProjects = filterProjects;
    m_selectedProjects = selectedProjects;
    m_filterCategories = filterCategories;
    m_selectedCategories = selectedCategories;
    m_minAmount = minAmount;
    m_maxAmount = maxAmount;
    m_keyword = keyword.trimmed();

    if (m_filteringEnabled) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#elif QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        invalidateRowsFilter();
#else
        invalidateFilter();
#endif
    }
}
bool ExpenseFilterProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    if (!m_filteringEnabled || !sourceModel()) {
        return true;
    }

    const QModelIndex dateIdx = sourceModel()->index(sourceRow, 1, sourceParent);
    const QModelIndex projIdx = sourceModel()->index(sourceRow, 2, sourceParent);
    const QModelIndex catIdx  = sourceModel()->index(sourceRow, 3, sourceParent);
    const QModelIndex descIdx = sourceModel()->index(sourceRow, 4, sourceParent);
    const QModelIndex amtIdx  = sourceModel()->index(sourceRow, 5, sourceParent);

    const QString dateStr = sourceModel()->data(dateIdx, Qt::DisplayRole).toString();
    const QString project = sourceModel()->data(projIdx, Qt::DisplayRole).toString();
    const QString category = sourceModel()->data(catIdx, Qt::DisplayRole).toString();
    const QString description = sourceModel()->data(descIdx, Qt::DisplayRole).toString();

    bool amountOk = false;
    const double amount = sourceModel()->data(amtIdx, Qt::EditRole).toDouble(&amountOk);

    // 1. Date range filter
    if (m_useDateRange) {
        const QDate rowDate = QDate::fromString(dateStr, "yyyy-MM-dd");
        if (!rowDate.isValid()) {
            return false;
        }
        if (m_startDate.isValid() && rowDate < m_startDate) {
            return false;
        }
        if (m_endDate.isValid() && rowDate > m_endDate) {
            return false;
        }
    }

    // 2. Multi-select Projects filter
    if (m_filterProjects && !m_selectedProjects.contains(project)) {
        return false;
    }

    // 3. Multi-select Categories filter
    if (m_filterCategories && !m_selectedCategories.contains(category)) {
        return false;
    }

    // 4. Min/Max Amount range filter
    constexpr double eps = 1e-9;
    if (!amountOk || amount < (m_minAmount - eps) || amount > (m_maxAmount + eps)) {
        return false;
    }

    // 5. Case-insensitive Keyword search across visible columns
    if (!m_keyword.isEmpty()) {
        const QString amountStr = QString::number(amount, 'f', 2);
        const bool matchesKeyword =
            dateStr.contains(m_keyword, Qt::CaseInsensitive) ||
            project.contains(m_keyword, Qt::CaseInsensitive) ||
            category.contains(m_keyword, Qt::CaseInsensitive) ||
            description.contains(m_keyword, Qt::CaseInsensitive) ||
            amountStr.contains(m_keyword, Qt::CaseInsensitive);
        if (!matchesKeyword) {
            return false;
        }
    }

    return true;
}

bool ExpenseFilterProxyModel::lessThan(const QModelIndex &sourceLeft, const QModelIndex &sourceRight) const
{
    if (sourceLeft.column() == 5) {
        return sourceModel()->data(sourceLeft, Qt::EditRole).toDouble() <
               sourceModel()->data(sourceRight, Qt::EditRole).toDouble();
    }
    if (sourceLeft.column() == 1) {
        const QDate leftDate = QDate::fromString(
            sourceModel()->data(sourceLeft, Qt::DisplayRole).toString(), "yyyy-MM-dd");
        const QDate rightDate = QDate::fromString(
            sourceModel()->data(sourceRight, Qt::DisplayRole).toString(), "yyyy-MM-dd");
        if (leftDate.isValid() && rightDate.isValid()) {
            return leftDate < rightDate;
        }
    }
    return QString::localeAwareCompare(
               sourceModel()->data(sourceLeft, Qt::DisplayRole).toString(),
               sourceModel()->data(sourceRight, Qt::DisplayRole).toString()) < 0;
}
