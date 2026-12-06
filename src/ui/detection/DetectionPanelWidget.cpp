#include "DetectionPanelWidget.h"
#include "ui_DetectionPanelWidget.h"
#include "../../utils/Logger.h"
#include <QMessageBox>

DetectionPanelWidget::DetectionPanelWidget(
    DetectionTaskManager* taskManager,
    QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::DetectionPanelWidget)
    , _taskManager(taskManager)
{
    ui->setupUi(this);

    ui->tableResults->setColumnCount(6);
    ui->tableResults->setHorizontalHeaderLabels({ "序号", "来源/类别", "位置或节点", "面积/耗时", "置信度/指标", "判定" });
    ui->tableResults->horizontalHeader()->setStretchLastSection(true);

    if (_taskManager)
    {
        connect(_taskManager, &DetectionTaskManager::TaskListChanged, this, &DetectionPanelWidget::OnTaskListChanged);
        connect(_taskManager, &DetectionTaskManager::ActiveTaskChanged, this, &DetectionPanelWidget::OnTaskSelectionChanged);
        RefreshTaskComboBox();
    }

    connect(ui->cbTasks, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DetectionPanelWidget::OnTaskSelectionChanged);
    connect(ui->btnNewCountTask, &QPushButton::clicked, this, &DetectionPanelWidget::OnNewCountTaskClicked);
    connect(ui->btnNewDefectTask, &QPushButton::clicked, this, &DetectionPanelWidget::OnNewDefectTaskClicked);
    connect(ui->btnDeleteTask, &QPushButton::clicked, this, &DetectionPanelWidget::OnDeleteTaskClicked);
    connect(ui->btnRun, &QPushButton::clicked, this, &DetectionPanelWidget::OnRunClicked);
    connect(ui->btnBatchTest, &QPushButton::clicked, this, &DetectionPanelWidget::OnBatchTestClicked);
}

DetectionPanelWidget::~DetectionPanelWidget()
{
    delete ui;
}

void DetectionPanelWidget::SetFlowGraph(FlowGraph* flowGraph)
{
    _flowGraph = flowGraph;
    if (_flowGraph)
    {
        connect(_flowGraph, &FlowGraph::GraphChanged, this, &DetectionPanelWidget::RefreshFlowStatus);
    }
    RefreshFlowStatus();
}

void DetectionPanelWidget::RefreshFlowStatus()
{
    if (!_flowGraph)
    {
        ui->lblFlowBindingInfo->setText("尚未绑定算法流程图。");
        return;
    }

    int nodeCount = _flowGraph->GetNodeCount();
    int edgeCount = static_cast<int>(_flowGraph->GetEdges().size());
    bool hasVerdict = false;
    bool hasLocate = false;
    for (const auto& n : _flowGraph->GetNodes())
    {
        if (!n || !n->Node)
        {
            continue;
        }
        const std::string t = n->Node->GetTypeName();
        if (t == "FinalVerdict" || t == "ThresholdCompare" || t == "LogicGate" ||
            t == "BlobInspection" || t == "SurfaceDefectInspection" || t == "CaliperMeasure")
        {
            hasVerdict = true;
        }
        if (t == "TemplateLocate" || t == "CircleLocate")
        {
            hasLocate = true;
        }
    }

    ui->lblFlowBindingInfo->setText(
        QString("已绑定当前算法流程图: %1 个节点 / %2 条连线 | 定位能力: %3 | 内置判定: %4\n"
                "提示：质检识别结果将实时执行并验证上述手动编辑的流程图。")
            .arg(nodeCount)
            .arg(edgeCount)
            .arg(hasLocate ? "✔ 已配置" : "未配置")
            .arg(hasVerdict ? "✔ 已配置(优先以流程判定为准)" : "未配置(将按兜底规则判定)"));
}

void DetectionPanelWidget::SetSourceImage(const cv::Mat& img)
{
    _sourceImage = img;
}

void DetectionPanelWidget::RefreshTaskComboBox()
{
    if (!_taskManager)
    {
        return;
    }

    ui->cbTasks->blockSignals(true);
    ui->cbTasks->clear();
    for (int i = 0; i < _taskManager->GetTaskCount(); ++i)
    {
        const auto* t = _taskManager->GetTask(i);
        if (t)
        {
            ui->cbTasks->addItem(QString::fromStdString(t->Name));
        }
    }
    int activeIdx = _taskManager->GetActiveTaskIndex();
    if (activeIdx >= 0 && activeIdx < ui->cbTasks->count())
    {
        ui->cbTasks->setCurrentIndex(activeIdx);
    }
    ui->cbTasks->blockSignals(false);

    LoadTaskToUi(_taskManager->GetActiveTask());
}

void DetectionPanelWidget::OnTaskListChanged()
{
    RefreshTaskComboBox();
}

void DetectionPanelWidget::OnTaskSelectionChanged(int index)
{
    if (_taskManager && index >= 0 && index < _taskManager->GetTaskCount())
    {
        _taskManager->SetActiveTaskIndex(index);
        LoadTaskToUi(_taskManager->GetTask(index));
    }
}

void DetectionPanelWidget::LoadTaskToUi(const DetectionTask* task)
{
    if (!task)
    {
        return;
    }

    for (int i = 0; i < task->Rules.size(); ++i)
    {
        QJsonObject r = task->Rules[i].toObject();
        if (r.contains("expectedCount"))
        {
            ui->sbExpectedCount->setValue(r["expectedCount"].toInt(12));
        }
        if (r.contains("maxCount") && (r["ruleType"].toString() == "defect" || r.contains("defectClass")))
        {
            ui->sbMaxDefects->setValue(r["maxCount"].toInt(0));
        }
    }
}

void DetectionPanelWidget::SaveUiToTask(DetectionTask* task)
{
    if (!task)
    {
        return;
    }

    QJsonArray rules = task->Rules;
    for (int i = 0; i < rules.size(); ++i)
    {
        QJsonObject r = rules[i].toObject();
        if (r.contains("expectedCount"))
        {
            r["expectedCount"] = ui->sbExpectedCount->value();
            rules[i] = r;
        }
        if (r.contains("maxCount") && (r["ruleType"].toString() == "defect" || r.contains("defectClass")))
        {
            r["maxCount"] = ui->sbMaxDefects->value();
            rules[i] = r;
        }
    }
    task->Rules = rules;
}

void DetectionPanelWidget::OnNewCountTaskClicked()
{
    if (_taskManager)
    {
        int newIdx = _taskManager->AddTask(DetectionTaskManager::CreateDefaultCountTask(12));
        _taskManager->SetActiveTaskIndex(newIdx);
    }
}

void DetectionPanelWidget::OnNewDefectTaskClicked()
{
    if (_taskManager)
    {
        int newIdx = _taskManager->AddTask(DetectionTaskManager::CreateDefaultDefectTask());
        _taskManager->SetActiveTaskIndex(newIdx);
    }
}

void DetectionPanelWidget::OnDeleteTaskClicked()
{
    if (_taskManager && _taskManager->GetTaskCount() > 1)
    {
        _taskManager->RemoveTask(_taskManager->GetActiveTaskIndex());
    }
    else
    {
        QMessageBox::information(this, "提示", "系统中至少需保留一个质检方案模板。");
    }
}

void DetectionPanelWidget::OnRunClicked()
{
    RunCurrentDetection();
}

void DetectionPanelWidget::RunCurrentDetection()
{
    if (_sourceImage.empty())
    {
        QMessageBox::warning(this, "警告", "当前主视图未加载有效图像，请先打开或拍摄图像！");
        return;
    }

    if (!_flowGraph || _flowGraph->GetNodeCount() == 0)
    {
        QMessageBox::warning(this, "流程为空", "当前算法流程图为空！\n请先在左侧“算法流程图”中编排算子，或点击“标准定位质检模板”快速体验。");
        return;
    }

    DetectionTask* activeTask = _taskManager ? _taskManager->GetActiveTask() : nullptr;
    if (activeTask)
    {
        SaveUiToTask(activeTask);
    }

    const DetectionTask* fallbackRules = ui->chkUseFallbackRules->isChecked() ? activeTask : nullptr;
    DetectionResult result;
    InspectionDecision decision;
    std::string errMsg;

    bool ok = DetectionExecutor::ExecuteFlowGraph(_sourceImage, *_flowGraph, fallbackRules, result, decision, errMsg);
    if (!ok)
    {
        ui->lblVerdict->setStyleSheet("font-size: 16px; font-weight: bold; padding: 6px; border-radius: 4px; background-color: #b71c1c; color: white;");
        ui->lblVerdict->setText("流程执行错误 (ERROR)");
        ui->lblVerdictReasons->setText(QString::fromStdString(errMsg));
        DisplayResult(result, decision);
        return;
    }

    DisplayResult(result, decision);
    emit DetectionExecuted(result.Visualization);
}

void DetectionPanelWidget::DisplayResult(const DetectionResult& result, const InspectionDecision& decision)
{
    if (decision.Status == InspectionStatus::Error)
    {
        ui->lblVerdict->setStyleSheet("font-size: 18px; font-weight: bold; padding: 6px; border-radius: 4px; background-color: #b71c1c; color: white;");
        ui->lblVerdict->setText("✘ 流程异常 [ ERROR ]");
    }
    else if (decision.IsOK())
    {
        ui->lblVerdict->setStyleSheet("font-size: 18px; font-weight: bold; padding: 6px; border-radius: 4px; background-color: #2e7d32; color: white;");
        ui->lblVerdict->setText("✔ 流程验证合格 [ PASS / OK ]");
    }
    else
    {
        ui->lblVerdict->setStyleSheet("font-size: 18px; font-weight: bold; padding: 6px; border-radius: 4px; background-color: #c62828; color: white;");
        ui->lblVerdict->setText("✘ 流程验证不合格 [ FAIL / NG ]");
    }

    QString reasonsText = "流程总耗时: " + QString::number(result.ExecutionTimeMs, 'f', 1) + " ms\n";
    for (const auto& r : decision.Reasons)
    {
        reasonsText += "• " + QString::fromStdString(r) + "\n";
    }
    ui->lblVerdictReasons->setText(reasonsText.trimmed());

    ui->tableResults->setRowCount(0);

    // 1. 流程节点级判定与耗时明细
    QJsonArray nodeMetrics = result.Statistics["nodeMetrics"].toArray();
    for (int i = 0; i < nodeMetrics.size(); ++i)
    {
        QJsonObject m = nodeMetrics[i].toObject();
        int verdict = m["verdict"].toInt(0);
        if (verdict == 0 && m["errorMessage"].toString().isEmpty())
        {
            continue;
        }
        int row = ui->tableResults->rowCount();
        ui->tableResults->insertRow(row);
        ui->tableResults->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
        ui->tableResults->setItem(row, 1, new QTableWidgetItem("[流程节点]"));
        ui->tableResults->setItem(row, 2, new QTableWidgetItem(m["displayName"].toString()));
        ui->tableResults->setItem(row, 3, new QTableWidgetItem(QString::number(m["durationMs"].toDouble(), 'f', 1) + " ms"));
        ui->tableResults->setItem(row, 4, new QTableWidgetItem(m["verdictReason"].toString()));

        QString vText = "OK";
        QColor vColor(76, 175, 80);
        if (verdict == 2)
        {
            vText = "NG";
            vColor = QColor(244, 67, 54);
        }
        else if (verdict == 3)
        {
            vText = "跳过";
            vColor = QColor(158, 158, 158);
        }
        else if (verdict == 4)
        {
            vText = "ERR";
            vColor = QColor(255, 152, 0);
        }
        auto* statusItem = new QTableWidgetItem(vText);
        statusItem->setForeground(QBrush(vColor));
        ui->tableResults->setItem(row, 5, statusItem);
    }

    // 2. 结构化目标项
    for (size_t i = 0; i < result.Objects.size(); ++i)
    {
        const auto& obj = result.Objects[i];
        int row = ui->tableResults->rowCount();
        ui->tableResults->insertRow(row);

        ui->tableResults->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
        ui->tableResults->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(obj.Label)));
        ui->tableResults->setItem(row, 2, new QTableWidgetItem(
            QString("(%1, %2, %3, %4)").arg(static_cast<int>(obj.Rect.x))
                                      .arg(static_cast<int>(obj.Rect.y))
                                      .arg(static_cast<int>(obj.Rect.width))
                                      .arg(static_cast<int>(obj.Rect.height))));
        ui->tableResults->setItem(row, 3, new QTableWidgetItem(QString::number(obj.Area, 'f', 1) + " px²"));
        ui->tableResults->setItem(row, 4, new QTableWidgetItem(QString::number(obj.Confidence, 'f', 2)));
        ui->tableResults->setItem(row, 5, new QTableWidgetItem("OK"));
    }

    // 3. 结构化缺陷项
    for (size_t i = 0; i < result.Defects.size(); ++i)
    {
        const auto& d = result.Defects[i];
        int row = ui->tableResults->rowCount();
        ui->tableResults->insertRow(row);

        ui->tableResults->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
        ui->tableResults->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(d.DefectDisplayName)));
        ui->tableResults->setItem(row, 2, new QTableWidgetItem(
            QString("(%1, %2, %3, %4)").arg(d.BoundingBox.x)
                                      .arg(d.BoundingBox.y)
                                      .arg(d.BoundingBox.width)
                                      .arg(d.BoundingBox.height)));
        ui->tableResults->setItem(row, 3, new QTableWidgetItem(QString::number(d.Area, 'f', 1) + " px²"));
        ui->tableResults->setItem(row, 4, new QTableWidgetItem(QString::number(d.Confidence, 'f', 2)));

        auto* statusItem = new QTableWidgetItem(d.IsNG ? "NG (超标)" : "OK (容限内)");
        if (d.IsNG)
        {
            statusItem->setForeground(QBrush(QColor(220, 20, 20)));
        }
        ui->tableResults->setItem(row, 5, statusItem);
    }
}

void DetectionPanelWidget::OnBatchTestClicked()
{
    emit BatchTestRequested();
}
