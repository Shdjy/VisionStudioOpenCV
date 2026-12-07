#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "MainWindow.h"
#include "ui_MainWindow.h"
#include "AboutDialog.h"
#include "MaskEditorDialog.h"
#include "detection/BatchTestDialog.h"
#include "ai/AiSettingsDialog.h"
#include "../core/FlowNodeAdapter.h"
#include "../core/FlowNodeRegistry.h"
#include "../core/OpRegistry.h"
#include "../bll/ProjectManager.h"
#include "../utils/Logger.h"
#include "../utils/ImageIoUtils.h"
#include "../utils/IconUtils.h"
#include "../utils/AppSettings.h"
#include <QApplication>
#include <QFileDialog>
#include <QLayout>
#include <QMessageBox>
#include <QResizeEvent>
#include <QStyle>
#include <QShowEvent>
#include <QTimer>

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#endif

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    setWindowIcon(QIcon(":/icons/app_icon.png"));

    InitUiAndDocks();
    SetupConnections();

    Logger::Info("MainWindow", "VisionStudio 系统初始化完成 (含通用智能检测与 AI 引擎)");

    LoadDefaultTestImage();
}

MainWindow::~MainWindow()
{
    delete ui;
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);

    if (_isFirstShow)
    {
        _isFirstShow = false;

#ifdef _WIN32
        // 启用 Windows 10/11 原生沉浸式暗色标题栏 (与整个 IDE 色调完美统一)
        HWND hwnd = (HWND)winId();
        if (hwnd)
        {
            BOOL darkMode = TRUE;
            DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
            DwmSetWindowAttribute(hwnd, 19, &darkMode, sizeof(darkMode));
        }
#endif

        // 1. 确保启动全屏最大化
        setWindowState(windowState() | Qt::WindowMaximized);

        // 2. 默认三栏比例：最左侧算子库默认适配文字长度，流程图与图像显示区平分剩余宽度(50%/50%)
        const int defaultDockWidth = _operatorTree ? _operatorTree->GetRecommendedWidth() : 210;
        resizeDocks({ _dockOperators }, { defaultDockWidth }, Qt::Horizontal);
        if (_centerSplitter)
        {
            int cw = std::max(400, ui->centralWidget->width());
            _centerSplitter->setSizes({ cw / 2, cw - cw / 2 });
        }

        // 最大化布局在事件循环首帧稳定后二次校准，使算子库适配文字且中央两侧严格平分宽度
        QTimer::singleShot(0, this, [this]() {
            if (!_dockOperators || !_operatorTree)
            {
                return;
            }
            const int targetDockW = _operatorTree->GetRecommendedWidth();
            if (_dockOperators->isVisible())
            {
                resizeDocks({ _dockOperators }, { targetDockW }, Qt::Horizontal);
            }
            if (layout())
            {
                layout()->activate();
            }
            if (_centerSplitter)
            {
                int cw = ui->centralWidget->width();
                if (cw <= 0)
                {
                    cw = std::max(400, width() - (_dockOperators->isVisible() ? targetDockW : 0));
                }
                _centerSplitter->setSizes({ cw / 2, cw - cw / 2 });
            }
        });
    }
}

void MainWindow::InitUiAndDocks()
{
    // 1. 配置 QMainWindow 现代高级停靠选项 (支持拖拽边缘自动吸附停靠、嵌套、多Tab分组)
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks | QMainWindow::GroupedDragging);
    setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

    // 2. 中央核心工作区：中间为算法流程图，右侧为图像效果显示（正下方按需展开直方图与剖面分析）
    _centerSplitter = new QSplitter(Qt::Horizontal, this);
    _centerSplitter->setChildrenCollapsible(false);

    _flowGraphWidget = new FlowGraphWidget(_centerSplitter);
    _flowGraphWidget->SetFlowGraph(&_flowGraph);
    _flowGraphWidget->setMinimumWidth(0);
    _flowGraphWidget->setMaximumWidth(QWIDGETSIZE_MAX);

    _rightViewSplitter = new QSplitter(Qt::Vertical, _centerSplitter);
    _rightViewSplitter->setChildrenCollapsible(false);
    _rightViewSplitter->setMinimumWidth(0);
    _rightViewSplitter->setMaximumWidth(QWIDGETSIZE_MAX);

    _imageViewer = new ImageViewer(_rightViewSplitter);
    _imageViewer->setMinimumWidth(0);
    _imageViewer->setMaximumWidth(QWIDGETSIZE_MAX);
    _histogramWidget = new HistogramWidget(_rightViewSplitter);
    _histogramWidget->hide(); // 仅在工具栏点击“测线剖面”时于右侧图像正下方显示

    _rightViewSplitter->addWidget(_imageViewer);
    _rightViewSplitter->addWidget(_histogramWidget);
    _rightViewSplitter->setStretchFactor(0, 3);
    _rightViewSplitter->setStretchFactor(1, 1);

    _centerSplitter->addWidget(_flowGraphWidget);
    _centerSplitter->addWidget(_rightViewSplitter);
    _centerSplitter->setStretchFactor(0, 1);
    _centerSplitter->setStretchFactor(1, 1);
    ui->centralLayout->addWidget(_centerSplitter);

    // 辅助配置 Lambda: 保证每个 DockWidget 均可自由脱离、任意边停靠、边缘吸附
    auto configureDock = [](QDockWidget* dock) {
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
    };

    // 3. 最左侧 Dock: 算子库（不限制最小宽度以支持手动拖小，悬停时自动恢复至适配文字的默认宽度）
    _dockOperators = new QDockWidget("算子库", this);
    _dockOperators->setObjectName("dockOperators");
    configureDock(_dockOperators);
    _dockOperators->setMinimumWidth(0);
    _dockOperators->setMaximumWidth(QWIDGETSIZE_MAX);
    _dockOperators->setAttribute(Qt::WA_Hover, true);
    _dockOperators->setMouseTracking(true);
    _operatorTree = new OperatorTreeWidget(_dockOperators);
    _dockOperators->setWidget(_operatorTree);
    _dockOperators->installEventFilter(this);
    _operatorTree->installEventFilter(this);
    addDockWidget(Qt::LeftDockWidgetArea, _dockOperators);

    // 4. 浮动节点参数与 ROI 编辑弹窗（弹出并锚定于流程图区域，避免遮挡右侧图像视口）
    _nodeParamDialog = new NodePropertyDialog(this);
    _nodeParamDialog->SetAnchorRegionWidget(_flowGraphWidget);
    _propertyPanel = _nodeParamDialog->GetPropertyPanel();
    _propertyPanel->SetPipelineManager(&_pipelineManager);
    _propertyPanel->SetFlowGraph(&_flowGraph);

    // 5. 辅助停靠面板（默认全部隐藏以保证主界面三栏干净开阔，可通过工具栏快捷切换）
    _dockDetection = new QDockWidget("智能检测与质检 (Inspection)", this);
    _dockDetection->setObjectName("dockDetection");
    configureDock(_dockDetection);
    _detectionPanel = new DetectionPanelWidget(&_taskManager, _dockDetection);
    _detectionPanel->SetFlowGraph(&_flowGraph);
    _dockDetection->setWidget(_detectionPanel);
    addDockWidget(Qt::RightDockWidgetArea, _dockDetection);
    _dockDetection->hide();

    _dockAi = new QDockWidget("AI 智能视觉助手 (AI Assistant)", this);
    _dockAi->setObjectName("dockAi");
    configureDock(_dockAi);
    _aiAssistant = new AiAssistantWidget(&_pipelineManager, &_taskManager, _dockAi);
    _aiAssistant->SetFlowGraph(&_flowGraph);
    _dockAi->setWidget(_aiAssistant);
    addDockWidget(Qt::RightDockWidgetArea, _dockAi);
    _dockAi->hide();

    _dockCode = new QDockWidget("多语言代码生成 (Code Generation)", this);
    _dockCode->setObjectName("dockCode");
    configureDock(_dockCode);
    _codePreview = new CodePreviewWidget(_dockCode);
    _codePreview->SetPipelineManager(&_pipelineManager);
    _codePreview->SetFlowGraph(&_flowGraph);
    _dockCode->setWidget(_codePreview);
    addDockWidget(Qt::BottomDockWidgetArea, _dockCode);
    _dockCode->hide();

    _dockLog = new QDockWidget("运行日志与控制台 (Log Console)", this);
    _dockLog->setObjectName("dockLog");
    configureDock(_dockLog);
    _logPanel = new LogPanelWidget(_dockLog);
    _dockLog->setWidget(_logPanel);
    addDockWidget(Qt::BottomDockWidgetArea, _dockLog);
    _dockLog->hide();

    tabifyDockWidget(_dockDetection, _dockAi);
    tabifyDockWidget(_dockCode, _dockLog);

    // 12. 设置工具栏与菜单项专属图标
    ui->mainToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    ui->mainToolBar->setIconSize(QSize(22, 22));

    ui->actionOpenImage->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    ui->actionSaveImage->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
    ui->actionImportProject->setIcon(IconUtils::CreateImportIcon());
    ui->actionExportProject->setIcon(IconUtils::CreateExportIcon());
    ui->actionRunPipeline->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    ui->actionToggleAllSteps->setIcon(IconUtils::CreateSelectAllIcon(QColor(76, 175, 80), 32));
    ui->actionCreateBranch->setIcon(style()->standardIcon(QStyle::SP_FileDialogNewFolder));
    ui->actionClearPipeline->setIcon(style()->standardIcon(QStyle::SP_TrashIcon));
    ui->actionResetLayout->setIcon(style()->standardIcon(QStyle::SP_DesktopIcon));
    ui->actionAbout->setIcon(QIcon(":/icons/app_icon.png"));

    // 13. 工具栏快捷动作扩展
    ui->mainToolBar->addSeparator();

    auto* actionCreateMask = new QAction(style()->standardIcon(QStyle::SP_FileDialogListView), "创建/编辑交互式掩码", this);
    actionCreateMask->setToolTip("一键可视化绘制或生成局部掩码 (Alt+M)");
    actionCreateMask->setStatusTip("弹出工作台鼠标拖动选区或根据阈值自动生成局部掩码");
    actionCreateMask->setShortcut(QKeySequence("Alt+M"));
    connect(actionCreateMask, &QAction::triggered, this, &MainWindow::OnCreateMaskDialog);
    ui->mainToolBar->addAction(actionCreateMask);

    // 测线灰度剖面分析（开启时在右侧图像正下方显示直方图与剖面分析面板）
    auto* actionLineProfile = new QAction(IconUtils::CreateLineProfileIcon(), "测线灰度剖面", this);
    actionLineProfile->setCheckable(true);
    actionLineProfile->setChecked(false);
    actionLineProfile->setToolTip("开启/关闭测线灰度剖面与直方图分析 (L)");
    actionLineProfile->setStatusTip("在右侧图像中拖动绘制测线，并在图像正下方实时显示直方图与剖面曲线");
    actionLineProfile->setShortcut(QKeySequence("L"));
    connect(actionLineProfile, &QAction::toggled, this, [this](bool active) {
        _imageViewer->SetLineProfileActive(active);
        if (_histogramWidget)
        {
            _histogramWidget->setVisible(active);
            if (active && _rightViewSplitter)
            {
                int totalH = std::max(400, _rightViewSplitter->height());
                _rightViewSplitter->setSizes({ totalH * 64 / 100, totalH * 36 / 100 });
            }
        }
    });
    connect(_imageViewer, &ImageViewer::LineProfileModeChanged, this, [this, actionLineProfile](bool active) {
        actionLineProfile->blockSignals(true);
        actionLineProfile->setChecked(active);
        actionLineProfile->blockSignals(false);
        if (_histogramWidget)
        {
            _histogramWidget->setVisible(active);
        }
    });
    ui->mainToolBar->addAction(actionLineProfile);

    // 智能检测 Dock 快捷唤出 (默认隐藏，点击按需展开)
    auto* actionToggleDetection = new QAction(IconUtils::CreateInspectionReticleIcon(QColor(46, 125, 50)), "智能检测与质检面板", this);
    actionToggleDetection->setCheckable(true);
    actionToggleDetection->setChecked(false);
    actionToggleDetection->setToolTip("显示/隐藏 智能检测与质检面板 (Alt+D)");
    actionToggleDetection->setStatusTip("打开目标计数与工件表面缺陷检测面板");
    actionToggleDetection->setShortcut(QKeySequence("Alt+D"));
    connect(actionToggleDetection, &QAction::triggered, this, &MainWindow::OnToggleDetectionDock);
    connect(_dockDetection, &QDockWidget::visibilityChanged, actionToggleDetection, &QAction::setChecked);
    ui->mainToolBar->addAction(actionToggleDetection);

    // AI 视觉助手 Dock 快捷唤出 (专属高科技 AI 星芒图标)
    auto* actionToggleAi = new QAction(IconUtils::CreateAiSparkleIcon(QColor(147, 51, 234)), "AI 视觉助手", this);
    actionToggleAi->setCheckable(true);
    actionToggleAi->setChecked(false);
    actionToggleAi->setToolTip("显示/隐藏 AI 智能视觉助手面板 (Alt+A)");
    actionToggleAi->setStatusTip("使用大模型自动获取模型并规划检测方案 (支持中途推理过程)");
    actionToggleAi->setShortcut(QKeySequence("Alt+A"));
    connect(actionToggleAi, &QAction::triggered, this, &MainWindow::OnToggleAiDock);
    connect(_dockAi, &QDockWidget::visibilityChanged, actionToggleAi, &QAction::setChecked);
    ui->mainToolBar->addAction(actionToggleAi);

    // AI 服务商与大模型设置 (CC Switch 风格独立设置窗口)
    auto* actionAiSettings = new QAction(IconUtils::CreateSettingsGearIcon(QColor(100, 116, 139)), "AI 服务商设置", this);
    actionAiSettings->setToolTip("打开 AI 服务商多配置管理中心 (CC Switch 风格) (Alt+S)");
    actionAiSettings->setStatusTip("配置与切换 OpenAI 兼容聚合、DeepSeek、OpenAI、本地 Ollama 服务商与密钥");
    actionAiSettings->setShortcut(QKeySequence("Alt+S"));
    connect(actionAiSettings, &QAction::triggered, this, &MainWindow::OnShowAiSettingsDialog);
    ui->mainToolBar->addAction(actionAiSettings);

    // 批量测试对话框快捷入口 (芯片质检矢量图标)
    auto* actionBatchTest = new QAction(IconUtils::CreateAiChipIcon(QColor(0, 150, 136)), "批量测试与统计评估", this);
    actionBatchTest->setToolTip("批量对整个文件夹图像执行检测并统计良品率 (Alt+B)");
    actionBatchTest->setStatusTip("批量执行质检并导出 CSV 报表");
    actionBatchTest->setShortcut(QKeySequence("Alt+B"));
    connect(actionBatchTest, &QAction::triggered, this, &MainWindow::OnShowBatchTestDialog);
    ui->mainToolBar->addAction(actionBatchTest);

    ui->mainToolBar->addSeparator();

    auto* actionToggleCode = new QAction(style()->standardIcon(QStyle::SP_FileDialogContentsView), "代码生成面板", this);
    actionToggleCode->setCheckable(true);
    actionToggleCode->setChecked(false);
    actionToggleCode->setToolTip("显示/隐藏 底部代码生成面板 (Alt+C)");
    actionToggleCode->setShortcut(QKeySequence("Alt+C"));
    connect(actionToggleCode, &QAction::triggered, this, &MainWindow::OnToggleCodeDock);
    connect(_dockCode, &QDockWidget::visibilityChanged, actionToggleCode, &QAction::setChecked);
    ui->mainToolBar->addAction(actionToggleCode);

    auto* actionToggleLog = new QAction(style()->standardIcon(QStyle::SP_MessageBoxInformation), "运行日志面板", this);
    actionToggleLog->setCheckable(true);
    actionToggleLog->setChecked(false);
    actionToggleLog->setToolTip("显示/隐藏 底部运行日志控制台 (Alt+L)");
    actionToggleLog->setShortcut(QKeySequence("Alt+L"));
    connect(actionToggleLog, &QAction::triggered, this, &MainWindow::OnToggleLogDock);
    connect(_dockLog, &QDockWidget::visibilityChanged, actionToggleLog, &QAction::setChecked);
    ui->mainToolBar->addAction(actionToggleLog);

    // 14. 视图菜单补充 Dock 控制
    ui->menuView->addAction(_dockOperators->toggleViewAction());
    ui->menuView->addAction(_dockDetection->toggleViewAction());
    ui->menuView->addAction(_dockAi->toggleViewAction());
    ui->menuView->addSeparator();
    ui->menuView->addAction(actionLineProfile);
    ui->menuView->addAction(actionCreateMask);
    ui->menuView->addAction(actionBatchTest);
    ui->menuView->addAction(actionToggleCode);
    ui->menuView->addAction(actionToggleLog);

    // 专属顶级菜单: 智能 AI 与检测 (&A)
    QMenu* menuAi = new QMenu("智能 AI 与检测 (&A)", this);
    menuAi->addAction(actionToggleAi);
    menuAi->addAction(actionAiSettings);
    menuAi->addSeparator();
    menuAi->addAction(actionToggleDetection);
    menuAi->addAction(actionBatchTest);
    ui->menuBar->insertMenu(ui->menuView->menuAction(), menuAi);

    // 15. 状态栏
    _lblStatusInfo = new QLabel("就绪", this);
    _lblPipelineTime = new QLabel("流水线耗时: 0.0 ms", this);
    _lblImageDim = new QLabel("图像: 未加载", this);

    ui->statusBar->addWidget(_lblStatusInfo, 1);
    ui->statusBar->addPermanentWidget(_lblPipelineTime);
    ui->statusBar->addPermanentWidget(_lblImageDim);
}

void MainWindow::OnCreateMaskDialog()
{
    const cv::Mat& currentMat = _imageViewer->GetCurrentImage();
    const cv::Mat& sourceMat = _currentSourceImage;
    if (currentMat.empty() && sourceMat.empty())
    {
        QMessageBox::warning(this, "提示", "请先加载或打开图像后再创建掩码！");
        return;
    }

    MaskEditorDialog dlg(currentMat.empty() ? sourceMat : currentMat, sourceMat, this);
    if (dlg.exec() == QDialog::Accepted)
    {
        auto op = dlg.GetConfiguredOperator();
        if (op)
        {
            std::string dispName = op->GetDisplayName();
            auto flowNode = std::make_unique<LegacyOpFlowNodeAdapter>(std::move(op));
            std::string nodeId = _flowGraph.AddNode(std::move(flowNode), QPointF(260.0, 140.0));
            _flowGraph.Execute(_openedSourceImage);
            _flowGraphWidget->SelectNode(QString::fromStdString(nodeId));
            Logger::Info("MainWindow", "已通过交互式掩码编辑器添加流程图节点: " + dispName);
        }
    }
}

void MainWindow::OnToggleCodeDock()
{
    if (_dockCode->isHidden())
    {
        _dockCode->show();
        _dockCode->raise();
        resizeDocks({ _dockCode }, { 240 }, Qt::Vertical);
    }
    else
    {
        if (_dockCode->visibleRegion().isEmpty())
        {
            _dockCode->raise();
        }
        else
        {
            _dockCode->hide();
        }
    }
}

void MainWindow::OnToggleLogDock()
{
    if (_dockLog->isHidden())
    {
        _dockLog->show();
        _dockLog->raise();
        resizeDocks({ _dockLog }, { 240 }, Qt::Vertical);
    }
    else
    {
        if (_dockLog->visibleRegion().isEmpty())
        {
            _dockLog->raise();
        }
        else
        {
            _dockLog->hide();
        }
    }
}

void MainWindow::OnToggleDetectionDock()
{
    if (_dockDetection->isHidden())
    {
        _dockDetection->show();
        _dockDetection->raise();
    }
    else
    {
        if (_dockDetection->visibleRegion().isEmpty())
        {
            _dockDetection->raise();
        }
        else
        {
            _dockDetection->hide();
        }
    }
}

void MainWindow::OnToggleAiDock()
{
    if (_dockAi->isHidden())
    {
        _dockAi->show();
        _dockAi->raise();
    }
    else
    {
        if (_dockAi->visibleRegion().isEmpty())
        {
            _dockAi->raise();
        }
        else
        {
            _dockAi->hide();
        }
    }
}

void MainWindow::OnShowBatchTestDialog()
{
    BatchTestDialog dlg(&_taskManager, &_flowGraph, this);
    dlg.exec();
}

void MainWindow::OnDetectionResultRendered(const cv::Mat& visualization)
{
    if (!visualization.empty())
    {
        _imageViewer->SetImage(visualization, _currentSourceImage);
        Logger::Info("MainWindow", "主视口已更新为流程驱动质检叠加图");
    }
}

void MainWindow::SetupConnections()
{
    // 菜单与工具栏
    connect(ui->actionOpenImage, &QAction::triggered, this, &MainWindow::OnOpenImage);
    connect(ui->actionSaveImage, &QAction::triggered, this, &MainWindow::OnSaveImage);
    connect(ui->actionImportProject, &QAction::triggered, this, &MainWindow::OnImportProject);
    connect(ui->actionExportProject, &QAction::triggered, this, &MainWindow::OnExportProject);
    connect(ui->actionRunPipeline, &QAction::triggered, this, &MainWindow::OnRunPipeline);
    connect(ui->actionToggleAllSteps, &QAction::triggered, this, [this]() {
        bool anyEnabled = false;
        for (const auto& n : _flowGraph.GetNodes())
        {
            if (n && n->Enabled)
            {
                anyEnabled = true;
                break;
            }
        }
        for (const auto& n : _flowGraph.GetNodes())
        {
            if (n)
            {
                _flowGraph.SetNodeEnabled(n->Id, !anyEnabled);
            }
        }
        _flowGraph.Execute(_openedSourceImage);
    });
    connect(ui->actionCreateBranch, &QAction::triggered, this, [this]() {
        _flowGraphWidget->AddNodeWithAutoConnect("ConditionBranch");
    });
    connect(ui->actionClearPipeline, &QAction::triggered, this, &MainWindow::OnClearPipeline);
    connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::OnAbout);
    connect(ui->actionResetLayout, &QAction::triggered, this, &MainWindow::OnResetLayout);
    connect(ui->actionExit, &QAction::triggered, this, &QWidget::close);

    // 算子添加联动
    connect(_operatorTree, &OperatorTreeWidget::OperatorAddRequested, this, &MainWindow::OnOperatorAddRequested);

    // DAG 流程图画布：单击切换节点预览，右键/双击打开参数与 ROI 编辑弹窗
    connect(_flowGraphWidget, &FlowGraphWidget::NodeSelected, this, &MainWindow::OnFlowNodeSelected);
    connect(_flowGraphWidget, &FlowGraphWidget::NodeEditRequested, this, &MainWindow::OnFlowNodeEditRequested);
    connect(_flowGraphWidget, &FlowGraphWidget::RunFlowRequested, this, &MainWindow::OnRunPipeline);
    connect(_nodeParamDialog, &NodePropertyDialog::RunFlowRequested, this, &MainWindow::OnRunPipeline);
    connect(&_flowGraph, &FlowGraph::ExecutionCompleted, this, &MainWindow::OnPipelineExecutionCompleted);

    // 属性面板与主视口 ROI 交互双向同步
    connect(_propertyPanel, &PropertyPanel::StartDrawRoiRequested, this, [this](RoiRole role, RoiShapeType shape) {
        if (!_currentSourceImage.empty())
        {
            _imageViewer->SetImage(_currentSourceImage, _currentSourceImage);
        }
        _imageViewer->StartRoiDrawing(role, shape);
        _lblStatusInfo->setText("✏️ 请在主视口拖动鼠标绘制 ROI（多边形左键加点、右键或双击结束）");
    });
    connect(_propertyPanel, &PropertyPanel::FocusRoiInSourceViewRequested, this, [this](const QString& nodeId) {
        if (!_currentSourceImage.empty())
        {
            _imageViewer->SetImage(_currentSourceImage, _currentSourceImage);
            SyncSelectedNodeRoisToViewer(nodeId);
            _lblStatusInfo->setText("⌖ 已切至原图编辑模式：可直接在主图拖拽 ROI 位置及手柄");
        }
    });
    connect(_propertyPanel, &PropertyPanel::NodeRoisChanged, this, &MainWindow::SyncSelectedNodeRoisToViewer);
    connect(_propertyPanel, &PropertyPanel::NodeTeachTriggered, this, &MainWindow::SyncSelectedNodeRoisToViewer);

    connect(_imageViewer, &ImageViewer::RoiDrawCompleted, this, [this](const RoiRegion& newRoi) {
        QString nodeId = _flowGraphWidget->GetSelectedNodeId();
        FlowGraphNode* gn = _flowGraph.FindNode(nodeId.toStdString());
        if (gn && gn->Node && gn->Node->SupportsRoi())
        {
            auto rois = gn->Node->GetRois();
            RoiRegion added = newRoi;
            added.Id = "roi_" + std::to_string(rois.size() + 1);
            added.Name = RoiRoleToDisplayName(added.Role) + "_" + std::to_string(rois.size() + 1);
            rois.push_back(added);
            gn->Node->SetRois(rois);
            _flowGraph.MarkDirtyFrom(gn->Id);
            _preserveSourceViewAfterRoiEdit = true;
            _flowGraph.Execute(_openedSourceImage);
            _propertyPanel->SetCurrentNode(nodeId);
            SyncSelectedNodeRoisToViewer(nodeId);
            _lblStatusInfo->setText("已添加 ROI: " + QString::fromStdString(added.Name) + "（可直接拖拽内部移动或拖手柄调大小）");
        }
    });

    connect(_imageViewer, &ImageViewer::RoisUpdated, this, [this](const std::vector<RoiRegion>& rois) {
        QString nodeId = _flowGraphWidget->GetSelectedNodeId();
        FlowGraphNode* gn = _flowGraph.FindNode(nodeId.toStdString());
        if (gn && gn->Node && gn->Node->SupportsRoi())
        {
            gn->Node->SetRois(rois);
            _flowGraph.MarkDirtyFrom(gn->Id);
            _preserveSourceViewAfterRoiEdit = true;
            _flowGraph.Execute(_openedSourceImage);
            _propertyPanel->SetCurrentNode(nodeId);
        }
    });

    // 检测面板与 AI 助手联动
    connect(_detectionPanel, &DetectionPanelWidget::DetectionExecuted, this, &MainWindow::OnDetectionResultRendered);
    connect(_detectionPanel, &DetectionPanelWidget::BatchTestRequested, this, &MainWindow::OnShowBatchTestDialog);

    connect(_aiAssistant, &AiAssistantWidget::DetectionTaskApplied, this, [this]() {
        _dockDetection->show();
        _dockDetection->raise();
    });
    connect(_aiAssistant, &AiAssistantWidget::PipelineStepsApplied, this, [this]() {
        _flowGraph.Execute(_openedSourceImage, true);
    });

    // 视口与直方图/剖面联动
    connect(_imageViewer, &ImageViewer::ImageUpdated, _histogramWidget, &HistogramWidget::UpdateHistogram);
    connect(_imageViewer, &ImageViewer::LineProfileUpdated, _histogramWidget, &HistogramWidget::UpdateLineProfile);
}

void MainWindow::SyncEffectiveSourceImage(const cv::Mat& img, const QString& labelSuffix)
{
    if (img.empty())
    {
        return;
    }

    _currentSourceImage = img.clone();
    _pipelineManager.SetSourceImage(_currentSourceImage);

    if (_propertyPanel)
    {
        _propertyPanel->SetSourceImage(_currentSourceImage);
    }
    if (_detectionPanel)
    {
        _detectionPanel->SetSourceImage(_currentSourceImage);
    }
    if (_aiAssistant)
    {
        _aiAssistant->SetCurrentSourceImage(_currentSourceImage);
    }

    _lblImageDim->setText(QString("图像: %1x%2%3")
                              .arg(_currentSourceImage.cols)
                              .arg(_currentSourceImage.rows)
                              .arg(labelSuffix));
}

void MainWindow::LoadDefaultTestImage()
{
    // 生成一张包含几何形状、渐变与模拟工件的高分辨率演示图
    cv::Mat defaultImg(600, 800, CV_8UC3, cv::Scalar(40, 40, 40));

    // 渐变底纹
    for (int r = 0; r < defaultImg.rows; ++r)
    {
        for (int c = 0; c < defaultImg.cols; ++c)
        {
            defaultImg.at<cv::Vec3b>(r, c)[0] = static_cast<uchar>(30 + 50.0 * c / defaultImg.cols);
            defaultImg.at<cv::Vec3b>(r, c)[1] = static_cast<uchar>(30 + 40.0 * r / defaultImg.rows);
            defaultImg.at<cv::Vec3b>(r, c)[2] = static_cast<uchar>(40 + 30.0 * (r + c) / (defaultImg.rows + defaultImg.cols));
        }
    }

    // 几何零件 (用于目标计数与形状分析测试)
    cv::rectangle(defaultImg, cv::Rect(50, 60, 200, 150), cv::Scalar(0, 165, 255), -1); // 橙色矩形
    cv::circle(defaultImg, cv::Point(400, 135), 75, cv::Scalar(0, 255, 128), -1);         // 绿色圆形
    cv::circle(defaultImg, cv::Point(650, 135), 70, cv::Scalar(255, 100, 0), 4);          // 蓝色圆环

    // 多边形
    std::vector<cv::Point> pts = { cv::Point(150, 480), cv::Point(80, 360), cv::Point(220, 360) };
    cv::fillPoly(defaultImg, pts, cv::Scalar(255, 255, 0));

    // 模拟 12 个瓶盖/圆形工件排列阵列 (便于开箱即测目标计数)
    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 4; ++col)
        {
            cv::Point pt(340 + col * 75, 340 + row * 65);
            cv::circle(defaultImg, pt, 24, cv::Scalar(230, 230, 230), -1);
            cv::circle(defaultImg, pt, 20, cv::Scalar(180, 180, 180), -1);
            cv::circle(defaultImg, pt, 12, cv::Scalar(120, 120, 120), -1);
        }
    }

    // 标定十字与线条
    cv::line(defaultImg, cv::Point(670, 310), cv::Point(780, 310), cv::Scalar(0, 0, 255), 2);
    cv::line(defaultImg, cv::Point(725, 260), cv::Point(725, 370), cv::Scalar(0, 0, 255), 2);

    // 文字
    cv::putText(defaultImg, "VisionStudio Industrial Test Target", cv::Point(40, 565),
                cv::FONT_HERSHEY_SIMPLEX, 0.75, cv::Scalar(255, 255, 255), 2);

    _openedSourceImage = defaultImg;
    if (_propertyPanel)
    {
        _propertyPanel->SetBaseSourceImage(_openedSourceImage);
    }
    SyncEffectiveSourceImage(defaultImg, " (内置工业测试靶标)");
    _imageViewer->SetImage(defaultImg, _currentSourceImage);

    Logger::Info("MainWindow", "已自动加载内置工业测试靶标 (含 12 个排列工件)");
}

void MainWindow::OnOpenImage()
{
    QString initialDir = AppSettings::GetLastDirectory(AppSettings::KeyImageDir);
    QString filePath = QFileDialog::getOpenFileName(this, "打开图像文件", initialDir, "Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff);;All Files (*.*)");
    if (filePath.isEmpty())
    {
        return;
    }

    AppSettings::SetLastDirectory(AppSettings::KeyImageDir, filePath);

    std::string ioError;
    cv::Mat img = ImageIoUtils::ReadImage(filePath.toUtf8().constData(), cv::IMREAD_COLOR, ioError);
    if (img.empty())
    {
        QMessageBox::critical(this, "打开失败", "无法读取该图像文件: " + filePath);
        Logger::Error("MainWindow", "读取图像失败: " + ioError);
        return;
    }

    _openedSourceImage = img;
    if (_propertyPanel)
    {
        _propertyPanel->SetBaseSourceImage(_openedSourceImage);
    }

    // 主工具栏重新打开图像时，将流程中图像源节点同步回主视口图像源模式
    for (const auto& n : _flowGraph.GetNodes())
    {
        if (n && n->Node && n->Node->GetTypeName() == "ImageSource")
        {
            n->Node->SetParameter("useExternalFile", false);
            _flowGraph.MarkDirtyFrom(n->Id);
        }
    }

    SyncEffectiveSourceImage(img);
    _imageViewer->SetImage(img, _currentSourceImage);

    Logger::Info("MainWindow", "成功打开图像: " + filePath.toStdString());

    _flowGraph.Execute(_openedSourceImage, true);
}

void MainWindow::OnSaveImage()
{
    cv::Mat outputMat = _flowGraph.GetLastSummary().FinalPreviewImage;
    if (outputMat.empty())
    {
        outputMat = _imageViewer->GetCurrentImage();
    }
    if (outputMat.empty())
    {
        QMessageBox::warning(this, "提示", "当前无有效图像可保存！");
        return;
    }

    QString defaultPath = AppSettings::GetDefaultFilePath(AppSettings::KeyImageDir, "processed_result.png");
    QString filePath = QFileDialog::getSaveFileName(this, "保存处理结果图像", defaultPath, "PNG Image (*.png);;JPEG Image (*.jpg);;BMP Image (*.bmp);;All Files (*.*)");
    if (filePath.isEmpty())
    {
        return;
    }

    AppSettings::SetLastDirectory(AppSettings::KeyImageDir, filePath);

    std::string ioError;
    if (ImageIoUtils::WriteImage(filePath.toUtf8().constData(), outputMat, ioError))
    {
        QMessageBox::information(this, "保存成功", "图像已成功保存至:\n" + filePath);
        Logger::Info("MainWindow", "图像已保存: " + filePath.toStdString());
    }
    else
    {
        QMessageBox::critical(this, "保存失败", "无法写入图像文件！");
        Logger::Error("MainWindow", "写入图像文件失败: " + ioError);
    }
}

void MainWindow::OnImportProject()
{
    QString initialDir = AppSettings::GetLastDirectory(AppSettings::KeyProjectDir);
    QString filePath = QFileDialog::getOpenFileName(this, "导入工程配置", initialDir, "VisionStudio Project (*.json *.vsproj);;All Files (*.*)");
    if (filePath.isEmpty())
    {
        return;
    }

    AppSettings::SetLastDirectory(AppSettings::KeyProjectDir, filePath);

    QString err;
    if (ProjectManager::LoadProject(_flowGraph, &_taskManager, filePath, err))
    {
        _flowGraph.Execute(_openedSourceImage, true);
        QMessageBox::information(this, "导入成功", "工程配置已成功加载到算法流程图与质检方案！");
        Logger::Info("MainWindow", "已导入工程配置: " + filePath.toStdString());
    }
    else
    {
        QMessageBox::critical(this, "导入失败", err);
        Logger::Error("MainWindow", "工程配置导入失败: " + err.toStdString());
    }
}

void MainWindow::OnExportProject()
{
    if (_flowGraph.GetNodeCount() == 0 && _taskManager.GetTaskCount() == 0)
    {
        QMessageBox::warning(this, "提示", "当前流程图与质检方案均为空，无法导出工程配置！");
        return;
    }

    QString defaultPath = AppSettings::GetDefaultFilePath(AppSettings::KeyProjectDir, "flow_project.json");
    QString filePath = QFileDialog::getSaveFileName(this, "导出工程配置", defaultPath, "VisionStudio Project (*.json *.vsproj);;All Files (*.*)");
    if (filePath.isEmpty())
    {
        return;
    }

    AppSettings::SetLastDirectory(AppSettings::KeyProjectDir, filePath);

    QString err;
    if (ProjectManager::SaveProject(_flowGraph, &_taskManager, filePath, err))
    {
        QMessageBox::information(this, "导出成功", "V3.0 流程图工程配置已保存至:\n" + filePath);
        Logger::Info("MainWindow", "已导出工程配置: " + filePath.toStdString());
    }
    else
    {
        QMessageBox::critical(this, "导出失败", err);
        Logger::Error("MainWindow", "工程配置导出失败: " + err.toStdString());
    }
}

void MainWindow::OnRunPipeline()
{
    Logger::Info("MainWindow", "手动触发执行整张 DAG 算法流程图...");
    _flowGraph.Execute(_openedSourceImage, true);
}

void MainWindow::OnClearPipeline()
{
    if (_flowGraph.GetNodeCount() == 0)
    {
        return;
    }
    _flowGraph.Clear();
    if (_flowGraphWidget)
    {
        _flowGraphWidget->SelectNode("");
    }
    _propertyPanel->SetCurrentNode("");
    _imageViewer->SetRoisOverlay({}, nullptr, false);
    if (!_openedSourceImage.empty())
    {
        SyncEffectiveSourceImage(_openedSourceImage);
        _imageViewer->SetImage(_openedSourceImage, _openedSourceImage);
    }
    _lblPipelineTime->setText("流程耗时: 0.0 ms");
}

void MainWindow::OnAbout()
{
    AboutDialog dlg(this);
    dlg.exec();
}

void MainWindow::OnResetLayout()
{
    _dockOperators->show();
    _dockDetection->hide();
    _dockAi->hide();
    _dockCode->hide();
    _dockLog->hide();

    const int targetDockW = _operatorTree ? _operatorTree->GetRecommendedWidth() : 210;
    resizeDocks({ _dockOperators }, { targetDockW }, Qt::Horizontal);
    if (layout())
    {
        layout()->activate();
    }
    if (_centerSplitter)
    {
        int cw = ui->centralWidget->width();
        if (cw <= 0)
        {
            cw = std::max(400, width() - targetDockW);
        }
        _centerSplitter->setSizes({ cw / 2, cw - cw / 2 });
    }
}

void MainWindow::OnOperatorAddRequested(const QString& opName)
{
    QString nodeId = _flowGraphWidget->AddNodeWithAutoConnect(opName);
    if (!nodeId.isEmpty())
    {
        _flowGraph.Execute(_openedSourceImage);
        Logger::Info("MainWindow", "流程图添加节点: " + opName.toStdString());
    }
}

void MainWindow::OnStepSelected(int index)
{
    _propertyPanel->SetCurrentStep(index);

    if (index >= 0 && index < _pipelineManager.GetStepCount())
    {
        const cv::Mat& stepOut = _pipelineManager.GetStepOutput(index);
        _imageViewer->SetImage(stepOut, _pipelineManager.GetSourceImage());
    }
    else
    {
        _imageViewer->SetImage(_pipelineManager.GetFinalOutput(), _pipelineManager.GetSourceImage());
    }
}

void MainWindow::OnFlowNodeSelected(const QString& nodeId)
{
    if (_nodeParamDialog && _nodeParamDialog->isVisible())
    {
        _propertyPanel->SetCurrentNode(nodeId);
        const FlowGraphNode* gn = _flowGraph.FindNode(nodeId.toStdString());
        if (gn && gn->Node)
        {
            QString title = gn->CustomLabel.empty()
                                ? QString::fromStdString(gn->Node->GetDisplayName())
                                : QString::fromStdString(gn->CustomLabel);
            _nodeParamDialog->setWindowTitle("⚙️ 参数与 ROI 编辑 - " + title);
        }
    }

    cv::Mat preview = !nodeId.isEmpty() ? _flowGraph.GetNodePreviewImage(nodeId.toStdString()) : cv::Mat();
    if (preview.empty())
    {
        preview = _flowGraph.GetLastSummary().FinalPreviewImage;
    }
    if (preview.empty())
    {
        preview = !_openedSourceImage.empty() ? _openedSourceImage : _currentSourceImage;
    }
    if (!preview.empty())
    {
        _imageViewer->SetImage(preview, _currentSourceImage);
    }
    SyncSelectedNodeRoisToViewer(nodeId);
}

void MainWindow::OnFlowNodeEditRequested(const QString& nodeId)
{
    if (!_nodeParamDialog || nodeId.isEmpty())
    {
        return;
    }
    OnFlowNodeSelected(nodeId);
    const FlowGraphNode* gn = _flowGraph.FindNode(nodeId.toStdString());
    QString title;
    if (gn && gn->Node)
    {
        title = gn->CustomLabel.empty()
                    ? QString::fromStdString(gn->Node->GetDisplayName())
                    : QString::fromStdString(gn->CustomLabel);
    }
    _nodeParamDialog->OpenForNode(nodeId, title);
}

void MainWindow::SyncSelectedNodeRoisToViewer(const QString& nodeId)
{
    const FlowGraphNode* gn = _flowGraph.FindNode(nodeId.toStdString());
    if (!gn || !gn->Node || !gn->Node->SupportsRoi())
    {
        _imageViewer->SetRoisOverlay({}, nullptr, false);
        return;
    }

    // 查找是否连入了上游定位节点的 FixturePose
    FixturePose activePose;
    const FixturePose* posePtr = nullptr;
    for (const auto& edge : _flowGraph.GetEdges())
    {
        if (edge.TargetNodeId == gn->Id && edge.TargetPort == "fixture")
        {
            if (const FlowGraphNode* srcGn = _flowGraph.FindNode(edge.SourceNodeId))
            {
                auto it = srcGn->LastOutput.Ports.find(edge.SourcePort);
                if (it != srcGn->LastOutput.Ports.end() && it->second.Type == PortDataType::FixturePose)
                {
                    activePose = it->second.GetFixture();
                    if (activePose.Valid)
                    {
                        posePtr = &activePose;
                    }
                    break;
                }
            }
        }
    }

    _imageViewer->SetRoisOverlay(gn->Node->GetRois(), posePtr, true);
}

void MainWindow::OnPipelineExecutionCompleted(double totalTimeMs)
{
    const auto& summary = _flowGraph.GetLastSummary();
    if (!summary.EffectiveSourceImage.empty())
    {
        SyncEffectiveSourceImage(summary.EffectiveSourceImage);
    }

    QString verdictTag = "";
    if (summary.GlobalVerdict == NodeVerdictStatus::Pass)
    {
        verdictTag = " | 判定: OK";
    }
    else if (summary.GlobalVerdict == NodeVerdictStatus::Fail)
    {
        verdictTag = " | 判定: NG";
    }
    _lblPipelineTime->setText(QString("流程耗时: %1 ms%2").arg(QString::number(totalTimeMs, 'f', 1), verdictTag));

    QString selId = _flowGraphWidget ? _flowGraphWidget->GetSelectedNodeId() : "";
    cv::Mat preview = !selId.isEmpty() ? _flowGraph.GetNodePreviewImage(selId.toStdString()) : cv::Mat();
    if (preview.empty())
    {
        preview = summary.FinalPreviewImage;
    }

    const bool preserveForRoiCrop = _preserveSourceViewAfterRoiEdit &&
                                    !_currentSourceImage.empty() &&
                                    !preview.empty() &&
                                    preview.size() != _currentSourceImage.size();
    _preserveSourceViewAfterRoiEdit = false;

    if (preserveForRoiCrop)
    {
        // 对于裁剪输出类算子，编辑 ROI 后保留原图背景以便用户继续拖拽微调大小与位置
        _imageViewer->SetImage(_currentSourceImage, _currentSourceImage);
        _lblStatusInfo->setText("已同步 ROI 并重算流程（保持原图编辑视图；点击节点或运行流程可查看裁剪输出）");
    }
    else if (!preview.empty())
    {
        _imageViewer->SetImage(preview, _currentSourceImage);
    }
    else if (!_openedSourceImage.empty())
    {
        _imageViewer->SetImage(_openedSourceImage, _openedSourceImage);
    }

    if (!selId.isEmpty())
    {
        if (_nodeParamDialog && _nodeParamDialog->isVisible())
        {
            const FlowGraphNode* gn = _flowGraph.FindNode(selId.toStdString());
            if (gn && gn->Node && gn->Node->GetTypeName() == "ImageSource")
            {
                _propertyPanel->SetCurrentNode(selId);
            }
        }
        SyncSelectedNodeRoisToViewer(selId);
    }
    else
    {
        if (_nodeParamDialog && _nodeParamDialog->isVisible())
        {
            _propertyPanel->SetCurrentNode("");
        }
        SyncSelectedNodeRoisToViewer("");
    }
}

void MainWindow::OnShowAiSettingsDialog()
{
    AiSettingsDialog dlg(this);
    dlg.exec();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (_dockOperators && _operatorTree && (watched == _dockOperators || watched == _operatorTree))
    {
        if (watched == _dockOperators && event->type() == QEvent::Resize && !_isAutoExpandingOperatorDock)
        {
            auto* re = static_cast<QResizeEvent*>(event);
            if (re->oldSize().width() > 0 &&
                re->size().width() < re->oldSize().width() &&
                (QApplication::mouseButtons() & Qt::LeftButton))
            {
                _operatorDockShrinkTimer.restart();
            }
        }
        else if ((event->type() == QEvent::HoverEnter ||
                  event->type() == QEvent::HoverMove ||
                  event->type() == QEvent::Enter) &&
                 !_isAutoExpandingOperatorDock &&
                 _dockOperators->isVisible() &&
                 !_dockOperators->isFloating() &&
                 QApplication::mouseButtons() == Qt::NoButton)
        {
            if (!_operatorDockShrinkTimer.isValid() || _operatorDockShrinkTimer.elapsed() >= 350)
            {
                const int defaultWidth = _operatorTree->GetRecommendedWidth();
                if (_dockOperators->width() < defaultWidth - 6)
                {
                    _isAutoExpandingOperatorDock = true;
                    resizeDocks({ _dockOperators }, { defaultWidth }, Qt::Horizontal);
                    QTimer::singleShot(120, this, [this]() {
                        _isAutoExpandingOperatorDock = false;
                    });
                }
            }
        }
    }

    return QMainWindow::eventFilter(watched, event);
}
