#include "PropertyPanel.h"
#include "ui_PropertyPanel.h"
#include "../core/FlowNodeRegistry.h"
#include "../utils/AppSettings.h"
#include "../utils/Logger.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

PropertyPanel::PropertyPanel(QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::PropertyPanel)
{
    ui->setupUi(this);

    ui->btnToggleDoc->setStyleSheet(
        "QPushButton { padding: 3px 8px; border-radius: 4px; background-color: #2b3542; "
        "color: #cfe0f5; border: 1px solid #3f4e61; font-size: 12px; }"
        "QPushButton:hover:enabled { background-color: #364659; border-color: #5dade2; }"
        "QPushButton:checked { background-color: #1f5c8f; color: #ffffff; border-color: #5dade2; font-weight: bold; }"
        "QPushButton:disabled { color: #6c7682; background-color: #23282e; border-color: #2e343b; }"
    );
    connect(ui->btnToggleDoc, &QPushButton::toggled, this, [this](bool checked) {
        SetPrincipleDocVisible(checked);
        Logger::Info("PropertyPanel", checked ? "用户展开查看算法原理指导" : "用户隐藏算法原理指导");
    });
    UpdatePrincipleDocButtonState(false);

    _executionDebounceTimer = new QTimer(this);
    _executionDebounceTimer->setSingleShot(true);
    _executionDebounceTimer->setInterval(150);
    connect(_executionDebounceTimer, &QTimer::timeout, this, [this]() {
        if (_flowGraph && !_pendingNodeId.isEmpty())
        {
            const QString nodeId = _pendingNodeId;
            _pendingNodeId.clear();
            _flowGraph->MarkDirtyFrom(nodeId.toStdString());
            const cv::Mat& execSrc = _baseSourceImage.empty() ? _sourceImage : _baseSourceImage;
            _flowGraph->Execute(execSrc);
            emit NodeParameterChanged(nodeId);
            return;
        }
        if (_pipelineMgr && _pendingStepIndex >= 0)
        {
            const int stepIndex = _pendingStepIndex;
            _pendingStepIndex = -1;
            _pipelineMgr->MarkDirtyFrom(stepIndex);
            _pipelineMgr->Execute();
            emit ParameterChanged(stepIndex);
        }
    });
}

PropertyPanel::~PropertyPanel()
{
    delete ui;
}

bool PropertyPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Wheel)
    {
        auto* spin = qobject_cast<QAbstractSpinBox*>(watched);
        if (spin && spin->hasFocus())
        {
            return false;
        }
        event->ignore();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void PropertyPanel::SetPipelineManager(PipelineManager* pipelineMgr)
{
    _pipelineMgr = pipelineMgr;
}

void PropertyPanel::SetFlowGraph(FlowGraph* flowGraph)
{
    _flowGraph = flowGraph;
}

void PropertyPanel::SetSourceImage(const cv::Mat& sourceImg)
{
    _sourceImage = sourceImg;
}

void PropertyPanel::SetBaseSourceImage(const cv::Mat& baseImg)
{
    _baseSourceImage = baseImg;
}

void PropertyPanel::SetPrincipleDocVisible(bool visible)
{
    const bool hasDoc = !ui->textDoc->toPlainText().trimmed().isEmpty();
    const bool actualVisible = visible && hasDoc;

    ui->groupDoc->setVisible(actualVisible);
    {
        QSignalBlocker blocker(ui->btnToggleDoc);
        ui->btnToggleDoc->setChecked(actualVisible);
    }
    ui->btnToggleDoc->setText(actualVisible ? "📖 隐藏原理" : "📖 算法原理");

    if (actualVisible && ui->contentSplitter)
    {
        const int totalH = ui->contentSplitter->height();
        if (totalH > 240)
        {
            const QList<int> sizes = ui->contentSplitter->sizes();
            if (sizes.size() == 2 && sizes[1] < 120)
            {
                const int paramH = std::max(180, totalH * 58 / 100);
                const int docH = std::max(140, totalH - paramH);
                ui->contentSplitter->setSizes({ paramH, docH });
            }
        }
    }
}

bool PropertyPanel::IsPrincipleDocVisible() const
{
    return ui->groupDoc->isVisible();
}

void PropertyPanel::UpdatePrincipleDocButtonState(bool hasDoc)
{
    ui->btnToggleDoc->setEnabled(hasDoc);
    if (!hasDoc)
    {
        SetPrincipleDocVisible(false);
    }
}

void PropertyPanel::ScheduleExecution(int stepIndex)
{
    _pendingNodeId.clear();
    _pendingStepIndex = stepIndex;
    _executionDebounceTimer->start();
}

void PropertyPanel::ScheduleFlowExecution(const QString& nodeId)
{
    _pendingStepIndex = -1;
    _pendingNodeId = nodeId;
    _executionDebounceTimer->start();
}

void PropertyPanel::SetCurrentStep(int stepIndex)
{
    _isPreviewMode = false;
    _previewFlowNode.reset();
    _currentNodeId.clear();
    _currentStepIndex = stepIndex;

    if (!_pipelineMgr)
    {
        ClearDynamicWidgets();
        ui->lblOpTitle->setText("未连接流水线");
        ui->lblOpDesc->setText("");
        ui->textDoc->clear();
        UpdatePrincipleDocButtonState(false);
        return;
    }

    PipelineStep* step = _pipelineMgr->GetStep(stepIndex);
    if (!step || !step->GetOpNode())
    {
        ClearDynamicWidgets();
        ui->lblOpTitle->setText("未选中算子");
        ui->lblOpDesc->setText("请在流程图中选择一个节点。");
        ui->textDoc->clear();
        UpdatePrincipleDocButtonState(false);
        return;
    }

    IOpNode* op = step->GetOpNode();
    ui->lblOpTitle->setText(QString::fromStdString(op->GetDisplayName()));
    ui->lblOpDesc->setText(QString::fromStdString(op->GetDescription()));
    const std::string doc = op->GetPrincipleDoc();
    ui->textDoc->setMarkdown(QString::fromStdString(doc));
    UpdatePrincipleDocButtonState(!doc.empty());

    ClearDynamicWidgets();
    BuildParamControlsFromList(
        op->GetParameters(),
        false,
        [this](const std::string& pName, const std::variant<int, double, bool, std::string>& val) {
            if (_pipelineMgr && _currentStepIndex >= 0)
            {
                PipelineStep* s = _pipelineMgr->GetStep(_currentStepIndex);
                if (s && s->GetOpNode())
                {
                    s->GetOpNode()->SetParameter(pName, val);
                    ScheduleExecution(_currentStepIndex);
                }
            }
        });
    ui->dynamicParamsLayout->addStretch();
}

void PropertyPanel::SetCurrentNode(const QString& nodeId)
{
    _isPreviewMode = false;
    _previewFlowNode.reset();
    _currentStepIndex = -1;
    _currentNodeId = nodeId;

    if (!_flowGraph || nodeId.isEmpty())
    {
        ClearDynamicWidgets();
        ui->lblOpTitle->setText("未选中流程节点");
        ui->lblOpDesc->setText("请在算法流程图中右键或双击节点编辑参数。");
        ui->textDoc->clear();
        UpdatePrincipleDocButtonState(false);
        return;
    }

    FlowGraphNode* gNode = _flowGraph->FindNode(nodeId.toStdString());
    if (!gNode || !gNode->Node)
    {
        ClearDynamicWidgets();
        ui->lblOpTitle->setText("未选中流程节点");
        ui->lblOpDesc->setText("");
        ui->textDoc->clear();
        UpdatePrincipleDocButtonState(false);
        return;
    }

    IFlowNode* fNode = gNode->Node.get();
    ui->lblOpTitle->setText(QString::fromStdString(fNode->GetDisplayName()));
    ui->lblOpDesc->setText(QString::fromStdString(fNode->GetDescription()));
    const std::string doc = fNode->GetPrincipleDoc();
    ui->textDoc->setMarkdown(QString::fromStdString(doc));
    UpdatePrincipleDocButtonState(!doc.empty());

    ClearDynamicWidgets();
    BuildRoiAndTeachSection(gNode);
    BuildParamControlsFromList(
        fNode->GetParameters(),
        false,
        [this, nodeId](const std::string& pName, const std::variant<int, double, bool, std::string>& val) {
            if (_flowGraph)
            {
                FlowGraphNode* n = _flowGraph->FindNode(nodeId.toStdString());
                if (n && n->Node)
                {
                    n->Node->SetParameter(pName, val);
                    ScheduleFlowExecution(nodeId);
                }
            }
        });
    BuildResultsSummarySection(gNode);
    ui->dynamicParamsLayout->addStretch();
}

void PropertyPanel::ShowOperatorPreview(const QString& opName)
{
    if (opName.isEmpty())
    {
        return;
    }

    auto node = FlowNodeRegistry::Instance().Create(opName.toStdString());
    if (!node)
    {
        return;
    }

    _isPreviewMode = true;
    _currentStepIndex = -1;
    _currentNodeId.clear();
    _previewFlowNode = std::move(node);

    ui->lblOpTitle->setText(QString("[教学预览] %1").arg(QString::fromStdString(_previewFlowNode->GetDisplayName())));
    ui->lblOpDesc->setText(QString("%1\n(💡 提示：双击或拖拽可将此节点加入流程图)")
                               .arg(QString::fromStdString(_previewFlowNode->GetDescription())));
    const std::string doc = _previewFlowNode->GetPrincipleDoc();
    ui->textDoc->setMarkdown(QString::fromStdString(doc));
    UpdatePrincipleDocButtonState(!doc.empty());
    SetPrincipleDocVisible(!doc.empty());

    ClearDynamicWidgets();
    auto* tipLabel = new QLabel("📌 默认参数配置展示 (加入流程图后可实时调参):", this);
    tipLabel->setStyleSheet("color: #f39c12; font-weight: bold; padding: 4px; background: #2d2d30; border-radius: 3px;");
    ui->dynamicParamsLayout->addWidget(tipLabel);

    BuildParamControlsFromList(_previewFlowNode->GetParameters(), true, nullptr);
    ui->dynamicParamsLayout->addStretch();
}

void PropertyPanel::ClearDynamicWidgets()
{
    QLayoutItem* child;
    while ((child = ui->dynamicParamsLayout->takeAt(0)) != nullptr)
    {
        if (child->widget())
        {
            child->widget()->deleteLater();
        }
        if (child->layout())
        {
            delete child->layout();
        }
        delete child;
    }
}

void PropertyPanel::BuildRoiAndTeachSection(FlowGraphNode* gNode)
{
    if (!gNode || !gNode->Node)
    {
        return;
    }

    IFlowNode* fNode = gNode->Node.get();
    const QString nodeId = QString::fromStdString(gNode->Id);

    // 1. 示教基准区块
    if (fNode->SupportsTeach())
    {
        auto* teachBox = new QGroupBox("🎯 基准示教 (Reference Teach)", this);
        auto* teachLayout = new QVBoxLayout(teachBox);

        auto* statusLbl = new QLabel(
            fNode->HasTeachData() ? "✅ 已保存示教模板与基准坐标系" : "⚠️ 尚未手动示教（执行时将自动回退当前图）",
            teachBox);
        statusLbl->setStyleSheet(fNode->HasTeachData() ? "color: #81c784;" : "color: #ffb74d;");
        teachLayout->addWidget(statusLbl);

        auto* btnTeach = new QPushButton("📌 将当前主图像设为示教基准", teachBox);
        btnTeach->setStyleSheet("background-color: #1565c0; color: white; font-weight: bold; padding: 5px;");
        connect(btnTeach, &QPushButton::clicked, this, [this, nodeId]() {
            if (!_flowGraph || _sourceImage.empty())
            {
                QMessageBox::warning(this, "示教提示", "请先加载标准良品图像后再执行示教！");
                return;
            }
            FlowGraphNode* n = _flowGraph->FindNode(nodeId.toStdString());
            if (!n || !n->Node)
            {
                return;
            }
            std::string errMsg;
            if (n->Node->TeachFromImage(_sourceImage, errMsg))
            {
                _flowGraph->MarkDirtyFrom(nodeId.toStdString());
                const cv::Mat& execSrc = _baseSourceImage.empty() ? _sourceImage : _baseSourceImage;
                _flowGraph->Execute(execSrc);
                emit NodeTeachTriggered(nodeId);
                SetCurrentNode(nodeId);
                Logger::Info("PropertyPanel", "节点示教基准成功: " + n->Node->GetDisplayName());
            }
            else
            {
                QMessageBox::warning(this, "示教失败", QString::fromStdString(errMsg));
            }
        });
        teachLayout->addWidget(btnTeach);
        ui->dynamicParamsLayout->addWidget(teachBox);
    }

    // 2. ROI 与位置修正区块
    if (fNode->SupportsRoi())
    {
        auto* roiBox = new QGroupBox("📐 ROI 区域与位置修正管理", this);
        auto* roiLayout = new QVBoxLayout(roiBox);

        auto* drawRow = new QHBoxLayout();
        auto* cbRole = new QComboBox(roiBox);
        cbRole->addItem("定位 ROI", static_cast<int>(RoiRole::Locating));
        cbRole->addItem("识别 ROI", static_cast<int>(RoiRole::Inspection));
        cbRole->addItem("屏蔽 ROI", static_cast<int>(RoiRole::ExcludeMask));
        cbRole->addItem("测量 ROI", static_cast<int>(RoiRole::Measurement));

        auto* cbShape = new QComboBox(roiBox);
        cbShape->addItem("矩形", static_cast<int>(RoiShapeType::Rectangle));
        cbShape->addItem("旋转矩形", static_cast<int>(RoiShapeType::RotatedRect));
        cbShape->addItem("圆形", static_cast<int>(RoiShapeType::Circle));
        cbShape->addItem("圆环", static_cast<int>(RoiShapeType::Ring));
        cbShape->addItem("多边形", static_cast<int>(RoiShapeType::Polygon));

        if (fNode->GetTypeName() == "TemplateLocate" || fNode->GetTypeName() == "CircleLocate")
        {
            cbRole->setCurrentIndex(0);
        }
        else if (fNode->GetTypeName() == "CaliperMeasure" || fNode->GetTypeName() == "FindLineCaliper")
        {
            cbRole->setCurrentIndex(3);
            if (fNode->GetTypeName() == "FindLineCaliper")
            {
                cbShape->setCurrentIndex(1); // 找线卡尺默认推荐旋转矩形以支持主图角度拖拽
            }
        }
        else
        {
            cbRole->setCurrentIndex(1);
        }

        auto* btnDraw = new QPushButton("✏️ 主图绘制", roiBox);
        btnDraw->setStyleSheet("background-color: #00796b; color: white; font-weight: bold;");
        connect(btnDraw, &QPushButton::clicked, this, [this, cbRole, cbShape]() {
            auto role = static_cast<RoiRole>(cbRole->currentData().toInt());
            auto shape = static_cast<RoiShapeType>(cbShape->currentData().toInt());
            emit StartDrawRoiRequested(role, shape);
        });

        drawRow->addWidget(cbRole);
        drawRow->addWidget(cbShape);
        drawRow->addWidget(btnDraw);
        roiLayout->addLayout(drawRow);

        const auto& rois = fNode->GetRois();
        if (rois.empty())
        {
            auto* emptyLbl = new QLabel("当前未配置 ROI（默认处理全图），可点击上方按钮在主视口绘制。", roiBox);
            emptyLbl->setStyleSheet("color: #9aa5b1; font-size: 11px;");
            emptyLbl->setWordWrap(true);
            roiLayout->addWidget(emptyLbl);
        }
        else
        {
            for (size_t idx = 0; idx < rois.size(); ++idx)
            {
                const RoiRegion& r = rois[idx];
                auto* itemFrame = new QWidget(roiBox);
                auto* itemLayout = new QHBoxLayout(itemFrame);
                itemLayout->setContentsMargins(0, 2, 0, 2);

                auto* chkEn = new QCheckBox(
                    QString("%1 (%2)").arg(QString::fromStdString(RoiRoleToDisplayName(r.Role)),
                                           QString::fromStdString(RoiShapeTypeToDisplayName(r.Shape))),
                    itemFrame);
                QString geomTip;
                if (r.Shape == RoiShapeType::Circle || r.Shape == RoiShapeType::Ring)
                {
                    geomTip = QString("中心:(%1, %2) 外径:%3")
                                  .arg(static_cast<int>(std::round(r.Center.x)))
                                  .arg(static_cast<int>(std::round(r.Center.y)))
                                  .arg(static_cast<int>(std::round(r.OuterRadius)));
                }
                else if (r.Shape == RoiShapeType::Polygon)
                {
                    geomTip = QString("中心:(%1, %2) 顶点数:%3")
                                  .arg(static_cast<int>(std::round(r.Center.x)))
                                  .arg(static_cast<int>(std::round(r.Center.y)))
                                  .arg(r.PolygonPoints.size());
                }
                else
                {
                    geomTip = QString("中心:(%1, %2) 尺寸:%3×%4")
                                  .arg(static_cast<int>(std::round(r.Center.x)))
                                  .arg(static_cast<int>(std::round(r.Center.y)))
                                  .arg(static_cast<int>(std::round(r.Width)))
                                  .arg(static_cast<int>(std::round(r.Height)));
                }
                chkEn->setToolTip(geomTip);
                chkEn->setChecked(r.Enabled);
                connect(chkEn, &QCheckBox::toggled, this, [this, nodeId, idx](bool checked) {
                    if (FlowGraphNode* n = _flowGraph ? _flowGraph->FindNode(nodeId.toStdString()) : nullptr)
                    {
                        auto list = n->Node->GetRois();
                        if (idx < list.size())
                        {
                            list[idx].Enabled = checked;
                            n->Node->SetRois(list);
                            emit NodeRoisChanged(nodeId);
                            ScheduleFlowExecution(nodeId);
                        }
                    }
                });

                auto* chkFix = new QCheckBox("跟随定位", itemFrame);
                chkFix->setChecked(r.BindToFixture);
                chkFix->setToolTip("启用后自动跟随上游定位节点的 FixturePose 平移与旋转");
                connect(chkFix, &QCheckBox::toggled, this, [this, nodeId, idx](bool checked) {
                    if (FlowGraphNode* n = _flowGraph ? _flowGraph->FindNode(nodeId.toStdString()) : nullptr)
                    {
                        auto list = n->Node->GetRois();
                        if (idx < list.size())
                        {
                            list[idx].BindToFixture = checked;
                            n->Node->SetRois(list);
                            emit NodeRoisChanged(nodeId);
                            ScheduleFlowExecution(nodeId);
                        }
                    }
                });

                auto* btnDel = new QPushButton("✕", itemFrame);
                btnDel->setFixedWidth(26);
                btnDel->setToolTip("删除此 ROI");
                connect(btnDel, &QPushButton::clicked, this, [this, nodeId, idx]() {
                    if (FlowGraphNode* n = _flowGraph ? _flowGraph->FindNode(nodeId.toStdString()) : nullptr)
                    {
                        auto list = n->Node->GetRois();
                        if (idx < list.size())
                        {
                            list.erase(list.begin() + static_cast<long>(idx));
                            n->Node->SetRois(list);
                            emit NodeRoisChanged(nodeId);
                            _flowGraph->MarkDirtyFrom(nodeId.toStdString());
                            const cv::Mat& execSrc = _baseSourceImage.empty() ? _sourceImage : _baseSourceImage;
                            _flowGraph->Execute(execSrc);
                            SetCurrentNode(nodeId);
                        }
                    }
                });

                itemLayout->addWidget(chkEn, 1);
                itemLayout->addWidget(chkFix);
                itemLayout->addWidget(btnDel);
                roiLayout->addWidget(itemFrame);
            }

            auto* roiFooter = new QHBoxLayout();
            auto* roiHintLbl = new QLabel("💡 主图可直接拖ROI内部移位，拖角/边手柄调大小", roiBox);
            roiHintLbl->setStyleSheet("color: #9aa5b1; font-size: 11px;");
            roiHintLbl->setWordWrap(true);

            auto* btnFocusSource = new QPushButton("⌖ 原图调框", roiBox);
            btnFocusSource->setToolTip("切回完整原图视图以直观拖拽调整所有 ROI 位置与大小");
            btnFocusSource->setStyleSheet("padding: 2px 6px; font-size: 11px;");
            connect(btnFocusSource, &QPushButton::clicked, this, [this, nodeId]() {
                emit FocusRoiInSourceViewRequested(nodeId);
            });

            roiFooter->addWidget(roiHintLbl, 1);
            roiFooter->addWidget(btnFocusSource);
            roiLayout->addLayout(roiFooter);
        }

        ui->dynamicParamsLayout->addWidget(roiBox);
    }
}

void PropertyPanel::BuildResultsSummarySection(const FlowGraphNode* gNode)
{
    if (!gNode || !gNode->Node)
    {
        return;
    }

    const auto& results = gNode->Node->GetLastResults();
    if (results.empty() && gNode->LastOutput.VerdictReason.empty() && gNode->LastError.empty())
    {
        return;
    }

    auto* resBox = new QGroupBox("📊 节点运行与判定明细", this);
    auto* resLayout = new QVBoxLayout(resBox);

    if (!gNode->LastError.empty())
    {
        auto* errLbl = new QLabel("❌ 运行异常: " + QString::fromStdString(gNode->LastError), resBox);
        errLbl->setStyleSheet("color: #ff6b6b; font-weight: bold;");
        errLbl->setWordWrap(true);
        resLayout->addWidget(errLbl);
    }
    else if (!gNode->LastOutput.VerdictReason.empty())
    {
        QString icon = (gNode->LastOutput.Verdict == NodeVerdictStatus::Pass)
                           ? "✔ "
                           : (gNode->LastOutput.Verdict == NodeVerdictStatus::Fail ? "✘ " : "ℹ ");
        auto* vLbl = new QLabel(icon + QString::fromStdString(gNode->LastOutput.VerdictReason), resBox);
        vLbl->setStyleSheet(gNode->LastOutput.Verdict == NodeVerdictStatus::Fail
                                ? "color: #ff6b6b; font-weight: bold;"
                                : "color: #81c784; font-weight: bold;");
        vLbl->setWordWrap(true);
        resLayout->addWidget(vLbl);
    }

    for (const auto& item : results)
    {
        QString valStr;
        if (std::holds_alternative<std::int64_t>(item.Value))
        {
            valStr = QString::number(std::get<std::int64_t>(item.Value));
        }
        else if (std::holds_alternative<double>(item.Value))
        {
            valStr = QString::number(std::get<double>(item.Value), 'f', 3);
        }
        else if (std::holds_alternative<bool>(item.Value))
        {
            valStr = std::get<bool>(item.Value) ? "True (合格)" : "False (不合格)";
        }
        else if (std::holds_alternative<std::string>(item.Value))
        {
            valStr = QString::fromStdString(std::get<std::string>(item.Value));
        }

        if (!item.Unit.empty())
        {
            valStr += " " + QString::fromStdString(item.Unit);
        }

        auto* rLbl = new QLabel(QString("• %1 (%2): %3")
                                    .arg(QString::fromStdString(item.DisplayName),
                                         QString::fromStdString(item.Name),
                                         valStr),
                                resBox);
        rLbl->setStyleSheet("color: #cfd8dc; font-size: 11px;");
        resLayout->addWidget(rLbl);
    }

    ui->dynamicParamsLayout->addWidget(resBox);
}

void PropertyPanel::BuildParamControlsFromList(
    std::vector<OpParameter>& params,
    bool isPreview,
    const std::function<void(const std::string&, const std::variant<int, double, bool, std::string>&)>& onParamChanged)
{
    for (size_t i = 0; i < params.size(); ++i)
    {
        OpParameter& param = params[i];
        std::string paramName = param.Name;

        auto* rowWidget = new QWidget(this);
        auto* rowLayout = new QVBoxLayout(rowWidget);
        rowLayout->setContentsMargins(2, 1, 2, 1);
        rowLayout->setSpacing(2);

        if (param.Type != ParamType::CheckBox)
        {
            auto* nameLabel = new QLabel(QString::fromStdString(param.DisplayName), rowWidget);
            nameLabel->setToolTip(QString::fromStdString(param.Tooltip));
            nameLabel->setStyleSheet("font-weight: bold; color: #5dade2;");
            rowLayout->addWidget(nameLabel);
        }

        if (param.Type == ParamType::IntSlider)
        {
            auto* ctrlLayout = new QHBoxLayout();
            auto* slider = new QSlider(Qt::Horizontal, rowWidget);
            auto* spinBox = new QSpinBox(rowWidget);

            slider->installEventFilter(this);
            spinBox->installEventFilter(this);
            slider->setFocusPolicy(Qt::NoFocus);
            spinBox->setFocusPolicy(Qt::ClickFocus);

            int minVal = std::holds_alternative<int>(param.MinValue) ? std::get<int>(param.MinValue) : 0;
            int maxVal = std::holds_alternative<int>(param.MaxValue) ? std::get<int>(param.MaxValue) : 100;
            int step = std::holds_alternative<int>(param.Step) ? std::get<int>(param.Step) : 1;
            if (step <= 0)
            {
                step = 1;
            }
            int curVal = param.GetInt();

            spinBox->setMinimumWidth(85);
            spinBox->setAlignment(Qt::AlignRight);
            spinBox->setRange(minVal, maxVal);
            spinBox->setSingleStep(step);
            spinBox->setValue(curVal);

            slider->setRange(minVal, maxVal);
            slider->setSingleStep(step);
            slider->setPageStep(std::max(step * 5, 10));
            slider->setValue(curVal);

            slider->setEnabled(!isPreview);
            spinBox->setEnabled(!isPreview);

            if (!isPreview && onParamChanged)
            {
                connect(slider, &QSlider::valueChanged, spinBox, &QSpinBox::setValue);
                connect(spinBox, QOverload<int>::of(&QSpinBox::valueChanged), slider, &QSlider::setValue);
                connect(spinBox, QOverload<int>::of(&QSpinBox::valueChanged), [onParamChanged, paramName](int val) {
                    onParamChanged(paramName, val);
                });
            }

            ctrlLayout->addWidget(slider, 1);
            ctrlLayout->addWidget(spinBox);
            rowLayout->addLayout(ctrlLayout);
        }
        else if (param.Type == ParamType::DoubleSlider)
        {
            auto* ctrlLayout = new QHBoxLayout();
            auto* slider = new QSlider(Qt::Horizontal, rowWidget);
            auto* spinBox = new QDoubleSpinBox(rowWidget);

            slider->installEventFilter(this);
            spinBox->installEventFilter(this);
            slider->setFocusPolicy(Qt::NoFocus);
            spinBox->setFocusPolicy(Qt::ClickFocus);

            double minVal = param.MinValue.index() == 0 ? std::get<int>(param.MinValue) : std::get<double>(param.MinValue);
            double maxVal = param.MaxValue.index() == 0 ? std::get<int>(param.MaxValue) : std::get<double>(param.MaxValue);
            double step = param.Step.index() == 0 ? std::get<int>(param.Step) : std::get<double>(param.Step);
            if (step <= 0.0)
            {
                step = (maxVal - minVal >= 100.0) ? 1.0 : ((maxVal - minVal >= 10.0) ? 0.1 : 0.01);
            }
            double curVal = param.GetDouble();

            int decimals = 2;
            if (step < 0.01)
            {
                decimals = 3;
            }
            else if (step >= 1.0 && maxVal >= 100.0)
            {
                decimals = 1;
            }

            int scale = (decimals >= 3) ? 1000 : ((decimals == 2) ? 100 : 10);
            if ((maxVal - minVal) * scale > 1000000.0)
            {
                scale = static_cast<int>(1000000.0 / (maxVal - minVal));
                if (scale < 1)
                {
                    scale = 1;
                }
            }

            spinBox->setMinimumWidth(85);
            spinBox->setAlignment(Qt::AlignRight);
            spinBox->setRange(minVal, maxVal);
            spinBox->setSingleStep(step);
            spinBox->setDecimals(decimals);
            spinBox->setValue(curVal);

            slider->setRange(static_cast<int>(minVal * scale), static_cast<int>(maxVal * scale));
            slider->setSingleStep(std::max(1, static_cast<int>(step * scale)));
            slider->setPageStep(std::max(5, static_cast<int>(step * scale * 5)));
            slider->setValue(static_cast<int>(curVal * scale));

            slider->setEnabled(!isPreview);
            spinBox->setEnabled(!isPreview);

            if (!isPreview && onParamChanged)
            {
                connect(slider, &QSlider::valueChanged, [spinBox, scale](int val) {
                    spinBox->setValue(val / static_cast<double>(scale));
                });

                connect(spinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), [slider, scale](double val) {
                    slider->blockSignals(true);
                    slider->setValue(static_cast<int>(val * scale));
                    slider->blockSignals(false);
                });

                connect(spinBox, QOverload<double>::of(&QDoubleSpinBox::valueChanged), [onParamChanged, paramName](double val) {
                    onParamChanged(paramName, val);
                });
            }

            ctrlLayout->addWidget(slider, 1);
            ctrlLayout->addWidget(spinBox);
            rowLayout->addLayout(ctrlLayout);
        }
        else if (param.Type == ParamType::ComboBox)
        {
            auto* combo = new QComboBox(rowWidget);
            combo->installEventFilter(this);
            combo->setFocusPolicy(Qt::StrongFocus);

            for (const auto& opt : param.EnumOptions)
            {
                combo->addItem(QString::fromStdString(opt));
            }
            combo->setCurrentIndex(param.GetInt());
            combo->setEnabled(!isPreview);

            if (!isPreview && onParamChanged)
            {
                connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), [onParamChanged, paramName](int idx) {
                    onParamChanged(paramName, idx);
                });
            }

            rowLayout->addWidget(combo);
        }
        else if (param.Type == ParamType::CheckBox)
        {
            auto* chk = new QCheckBox(QString::fromStdString(param.DisplayName), rowWidget);
            chk->setToolTip(QString::fromStdString(param.Tooltip));
            chk->setChecked(param.GetBool());
            chk->setEnabled(!isPreview);

            if (!isPreview && onParamChanged)
            {
                connect(chk, &QCheckBox::toggled, [onParamChanged, paramName](bool checked) {
                    onParamChanged(paramName, checked);
                });
            }

            rowLayout->addWidget(chk);
        }
        else if (param.Type == ParamType::FilePath)
        {
            if (paramName == "metricKey")
            {
                auto* keyEdit = new QLineEdit(QString::fromStdString(param.GetString()), rowWidget);
                keyEdit->setPlaceholderText("如 blob.count / defect.count / locate.score");
                keyEdit->setEnabled(!isPreview);
                if (!isPreview && onParamChanged)
                {
                    connect(keyEdit, &QLineEdit::editingFinished, [onParamChanged, keyEdit, paramName]() {
                        onParamChanged(paramName, keyEdit->text().trimmed().toStdString());
                    });
                }
                rowLayout->addWidget(keyEdit);
            }
            else
            {
                auto* fileLayout = new QHBoxLayout();
                auto* lineEdit = new QLineEdit(QString::fromStdString(param.GetString()), rowWidget);
                lineEdit->setPlaceholderText("请选择本地图像文件路径...");
                lineEdit->setReadOnly(true);
                lineEdit->setEnabled(!isPreview);

                auto* btnBrowse = new QPushButton("📁 浏览...", rowWidget);
                btnBrowse->setCursor(Qt::PointingHandCursor);
                btnBrowse->setEnabled(!isPreview);

                if (!isPreview && onParamChanged)
                {
                    connect(btnBrowse, &QPushButton::clicked, [this, lineEdit, onParamChanged, paramName]() {
                        QString initialDir = AppSettings::GetLastDirectory(AppSettings::KeyImageDir);
                        QString filePath = QFileDialog::getOpenFileName(
                            this,
                            "选择图像文件",
                            initialDir,
                            "图像文件 (*.png *.jpg *.jpeg *.bmp *.tif *.webp);;所有文件 (*.*)"
                        );
                        if (!filePath.isEmpty())
                        {
                            AppSettings::SetLastDirectory(AppSettings::KeyImageDir, filePath);
                            lineEdit->setText(filePath);
                            onParamChanged(paramName, filePath.toStdString());
                        }
                    });
                }

                fileLayout->addWidget(lineEdit, 1);
                fileLayout->addWidget(btnBrowse);
                rowLayout->addLayout(fileLayout);
            }
        }

        ui->dynamicParamsLayout->addWidget(rowWidget);
    }
}
