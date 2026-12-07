#include "FlowGraphWidget.h"
#include "../core/FlowNodeRegistry.h"
#include "../utils/Logger.h"
#include <QAction>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFontMetrics>
#include <QGraphicsEllipseItem>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <set>

namespace
{
/**
 * @brief 在移除节点前解析删除后的回退选中节点（优先直接上游输入节点，其次最后保留节点）
 */
QString FindFallbackNodeAfterRemoval(const FlowGraph& graph, const std::vector<std::string>& removedNodeIds)
{
    if (removedNodeIds.empty())
    {
        return "";
    }

    std::set<std::string> removedSet(removedNodeIds.begin(), removedNodeIds.end());

    // 1. 优先选中连向被删节点 "in" 端口的存活上游节点
    for (const auto& edge : graph.GetEdges())
    {
        if (removedSet.count(edge.TargetNodeId) > 0 &&
            removedSet.count(edge.SourceNodeId) == 0 &&
            edge.TargetPort == "in")
        {
            return QString::fromStdString(edge.SourceNodeId);
        }
    }

    // 2. 其次选中任意连向被删节点的存活上游节点
    for (const auto& edge : graph.GetEdges())
    {
        if (removedSet.count(edge.TargetNodeId) > 0 &&
            removedSet.count(edge.SourceNodeId) == 0)
        {
            return QString::fromStdString(edge.SourceNodeId);
        }
    }

    // 3. 若无直接上游连接，回退至当前保留的最后一个节点
    const auto& nodes = graph.GetNodes();
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
    {
        if (*it && removedSet.count((*it)->Id) == 0)
        {
            return QString::fromStdString((*it)->Id);
        }
    }

    return "";
}

constexpr double kNodeWidth = 216.0;
constexpr double kHeaderHeight = 32.0;
constexpr double kPortRowHeight = 22.0;
constexpr double kPortRadius = 5.5;
constexpr double kVertPortSlotWidth = 48.0;
constexpr double kVertHeaderHeight = 26.0;
constexpr double kVertNodeHeight = 96.0;

double ComputeNodeCardWidth(const IFlowNode* node, FlowOrientation orientation)
{
    if (!node || orientation == FlowOrientation::Horizontal)
    {
        return kNodeWidth;
    }

    int maxPorts = std::max<int>(1, static_cast<int>(std::max(node->GetInputPorts().size(), node->GetOutputPorts().size())));
    return std::max(kNodeWidth, maxPorts * kVertPortSlotWidth);
}

QColor GetCategoryHeaderColor(OpCategory cat)
{
    switch (cat)
    {
        case OpCategory::RoiAndFixture:
            return QColor(23, 107, 135);
        case OpCategory::LogicAndJudgment:
            return QColor(126, 58, 148);
        case OpCategory::ContourAnalysis:
        case OpCategory::HoughTransform:
            return QColor(46, 125, 91);
        case OpCategory::FeatureAndMatch:
            return QColor(178, 96, 32);
        default:
            return QColor(52, 73, 94);
    }
}

QColor GetVerdictBorderColor(NodeVerdictStatus status, bool selected, bool enabled)
{
    if (selected)
    {
        return QColor(64, 196, 255);
    }
    if (!enabled)
    {
        return QColor(110, 110, 110);
    }
    switch (status)
    {
        case NodeVerdictStatus::Pass:
            return QColor(76, 175, 80);
        case NodeVerdictStatus::Fail:
            return QColor(244, 67, 54);
        case NodeVerdictStatus::Error:
            return QColor(255, 152, 0);
        case NodeVerdictStatus::Skipped:
            return QColor(100, 100, 110);
        default:
            return QColor(85, 92, 102);
    }
}

QString VerdictBadgeText(NodeVerdictStatus status, bool enabled)
{
    if (!enabled)
    {
        return "禁用";
    }
    switch (status)
    {
        case NodeVerdictStatus::Pass:
            return "OK";
        case NodeVerdictStatus::Fail:
            return "NG";
        case NodeVerdictStatus::Skipped:
            return "跳过";
        case NodeVerdictStatus::Error:
            return "ERR";
        default:
            return "";
    }
}
} // namespace

// ============================================================================
// 内部图形图元：端口、连线、节点卡片
// ============================================================================

class FlowPortItem : public QGraphicsEllipseItem
{
public:
    QString NodeId;
    QString PortName;
    PortDataType DataType = PortDataType::Image;
    bool IsOutput = false;

    FlowPortItem(
        const QString& nodeId,
        const PortDescriptor& desc,
        bool isOutput,
        QGraphicsItem* parent = nullptr)
        : QGraphicsEllipseItem(-kPortRadius, -kPortRadius, kPortRadius * 2.0, kPortRadius * 2.0, parent)
        , NodeId(nodeId)
        , PortName(QString::fromStdString(desc.Name))
        , DataType(desc.Type)
        , IsOutput(isOutput)
    {
        QColor c(QString::fromStdString(PortDataTypeToColorHex(desc.Type)));
        setBrush(QBrush(c));
        setPen(QPen(QColor(25, 25, 30), 1.5));
        setToolTip(QString("%1 (%2)").arg(QString::fromStdString(desc.DisplayName),
                                          QString::fromStdString(PortDataTypeToString(desc.Type))));
        setZValue(5);
    }
};

class FlowEdgeItem : public QGraphicsPathItem
{
public:
    QString EdgeId;
    FlowPortItem* SrcPort = nullptr;
    FlowPortItem* DstPort = nullptr;
    FlowOrientation Orientation = FlowOrientation::Horizontal;

    FlowEdgeItem(const QString& edgeId, FlowPortItem* src, FlowPortItem* dst, FlowOrientation orientation)
        : EdgeId(edgeId)
        , SrcPort(src)
        , DstPort(dst)
        , Orientation(orientation)
    {
        setFlags(QGraphicsItem::ItemIsSelectable);
        setZValue(1);
        UpdatePath();
    }

    void UpdatePath()
    {
        if (!SrcPort || !DstPort)
        {
            return;
        }
        QPointF p1 = SrcPort->scenePos();
        QPointF p2 = DstPort->scenePos();

        QPainterPath path(p1);
        if (Orientation == FlowOrientation::Vertical)
        {
            double dy = std::max(45.0, std::abs(p2.y() - p1.y()) * 0.55);
            path.cubicTo(p1 + QPointF(0.0, dy), p2 - QPointF(0.0, dy), p2);
        }
        else
        {
            double dx = std::max(50.0, std::abs(p2.x() - p1.x()) * 0.55);
            path.cubicTo(p1 + QPointF(dx, 0.0), p2 - QPointF(dx, 0.0), p2);
        }
        setPath(path);

        QColor wireColor(QString::fromStdString(PortDataTypeToColorHex(SrcPort->DataType)));
        if (isSelected())
        {
            wireColor = QColor(255, 235, 59);
        }
        setPen(QPen(wireColor, isSelected() ? 3.2 : 2.2, Qt::SolidLine, Qt::RoundCap));
    }
};

class FlowNodeItem : public QGraphicsRectItem
{
public:
    QString NodeId;
    QMap<QString, FlowPortItem*> InputPortItems;
    QMap<QString, FlowPortItem*> OutputPortItems;

    std::function<void(const QString&, const QPointF&)> OnMovedCallback;
    std::function<void(const QString&)> OnSelectedCallback;

    FlowNodeItem(
        const FlowGraphNode* gNode,
        bool isSelectedNode,
        FlowOrientation orientation,
        std::function<void(const QString&, const QPointF&)> onMoved,
        std::function<void(const QString&)> onSelected)
        : NodeId(QString::fromStdString(gNode->Id))
        , OnMovedCallback(std::move(onMoved))
        , OnSelectedCallback(std::move(onSelected))
    {
        const auto inPorts = gNode->Node->GetInputPorts();
        const auto outPorts = gNode->Node->GetOutputPorts();
        const bool isVertical = (orientation == FlowOrientation::Vertical);
        const double nodeWidth = ComputeNodeCardWidth(gNode->Node.get(), orientation);
        const double headerHeight = isVertical ? kVertHeaderHeight : kHeaderHeight;
        double totalHeight = kVertNodeHeight;
        if (!isVertical)
        {
            int rows = std::max<int>(1, static_cast<int>(std::max(inPorts.size(), outPorts.size())));
            totalHeight = kHeaderHeight + rows * kPortRowHeight + 24.0;
        }

        setRect(0.0, 0.0, nodeWidth, totalHeight);
        setPos(gNode->Position);
        setFlags(QGraphicsItem::ItemIsMovable | QGraphicsItem::ItemIsSelectable | QGraphicsItem::ItemSendsGeometryChanges);
        setZValue(3);

        QColor borderColor = GetVerdictBorderColor(gNode->LastOutput.Verdict, isSelectedNode, gNode->Enabled);
        setPen(QPen(borderColor, isSelectedNode ? 2.6 : 1.6));
        setBrush(QBrush(gNode->Enabled ? QColor(37, 40, 46) : QColor(45, 45, 48, 190)));

        // 标题栏
        auto* headerRect = new QGraphicsRectItem(0.0, 0.0, nodeWidth, headerHeight, this);
        headerRect->setBrush(QBrush(GetCategoryHeaderColor(gNode->Node->GetCategory())));
        headerRect->setPen(Qt::NoPen);

        QString title = gNode->CustomLabel.empty()
                            ? QString::fromStdString(gNode->Node->GetDisplayName())
                            : QString::fromStdString(gNode->CustomLabel);
        QFont titleFont("Microsoft YaHei UI", 8, QFont::Bold);
        QFontMetrics titleFm(titleFont);
        title = titleFm.elidedText(title, Qt::ElideRight, static_cast<int>(nodeWidth - 16.0));
        auto* titleText = new QGraphicsSimpleTextItem(title, this);
        titleText->setBrush(QBrush(QColor(245, 247, 250)));
        titleText->setFont(titleFont);
        titleText->setPos(8.0, isVertical ? 6.0 : 7.0);

        // 状态与耗时栏
        QString badge = VerdictBadgeText(gNode->LastOutput.Verdict, gNode->Enabled);
        QString statusStr = QString("%1  %2 ms")
                                .arg(badge.isEmpty() ? "就绪" : badge)
                                .arg(QString::number(gNode->LastTimeMs, 'f', 1));
        auto* statusText = new QGraphicsSimpleTextItem(statusStr, this);
        QColor stColor = (gNode->LastOutput.Verdict == NodeVerdictStatus::Fail || !gNode->LastError.empty())
                             ? QColor(255, 110, 110)
                             : (gNode->LastOutput.Verdict == NodeVerdictStatus::Pass ? QColor(129, 230, 134) : QColor(175, 185, 195));
        statusText->setBrush(QBrush(stColor));
        statusText->setFont(QFont("Consolas", 8));
        statusText->setPos(8.0, isVertical ? 50.0 : (totalHeight - 19.0));

        // 端口创建：纵向流（上输入/下输出）与横向流（左输入/右输出）
        if (isVertical)
        {
            auto createVerticalPorts = [&](const std::vector<PortDescriptor>& ports, bool isOutput) {
                const size_t count = ports.size();
                if (count == 0)
                {
                    return;
                }
                const QFont portFont("Microsoft YaHei UI", 7);
                const QFontMetrics portFm(portFont);
                const double slotW = std::max(36.0, nodeWidth / static_cast<double>(count) - 4.0);
                const double portY = isOutput ? totalHeight : 0.0;
                const double lblY = isOutput ? (totalHeight - 25.0) : 30.0;
                auto& targetMap = isOutput ? OutputPortItems : InputPortItems;

                for (size_t i = 0; i < count; ++i)
                {
                    double portX = nodeWidth * static_cast<double>(i + 1) / static_cast<double>(count + 1);
                    auto* portItem = new FlowPortItem(NodeId, ports[i], isOutput, this);
                    portItem->setPos(portX, portY);
                    targetMap[QString::fromStdString(ports[i].Name)] = portItem;

                    QString elided = portFm.elidedText(QString::fromStdString(ports[i].DisplayName),
                                                       Qt::ElideRight,
                                                       static_cast<int>(slotW));
                    auto* lbl = new QGraphicsSimpleTextItem(elided, this);
                    lbl->setBrush(QBrush(QColor(200, 206, 214)));
                    lbl->setFont(portFont);
                    double textW = lbl->boundingRect().width();
                    double lblX = std::clamp(portX - textW * 0.5, 4.0, nodeWidth - textW - 4.0);
                    lbl->setPos(lblX, lblY);
                }
            };

            createVerticalPorts(inPorts, false);
            createVerticalPorts(outPorts, true);
        }
        else
        {
            for (size_t i = 0; i < inPorts.size(); ++i)
            {
                double py = kHeaderHeight + 12.0 + i * kPortRowHeight;
                auto* portItem = new FlowPortItem(NodeId, inPorts[i], false, this);
                portItem->setPos(0.0, py);
                InputPortItems[QString::fromStdString(inPorts[i].Name)] = portItem;

                auto* lbl = new QGraphicsSimpleTextItem(QString::fromStdString(inPorts[i].DisplayName), this);
                lbl->setBrush(QBrush(QColor(200, 206, 214)));
                lbl->setFont(QFont("Microsoft YaHei UI", 7));
                lbl->setPos(10.0, py - 7.0);
            }

            for (size_t i = 0; i < outPorts.size(); ++i)
            {
                double py = kHeaderHeight + 12.0 + i * kPortRowHeight;
                auto* portItem = new FlowPortItem(NodeId, outPorts[i], true, this);
                portItem->setPos(nodeWidth, py);
                OutputPortItems[QString::fromStdString(outPorts[i].Name)] = portItem;

                auto* lbl = new QGraphicsSimpleTextItem(QString::fromStdString(outPorts[i].DisplayName), this);
                lbl->setBrush(QBrush(QColor(200, 206, 214)));
                lbl->setFont(QFont("Microsoft YaHei UI", 7));
                double textW = lbl->boundingRect().width();
                lbl->setPos(nodeWidth - textW - 10.0, py - 7.0);
            }
        }
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override
    {
        if (change == ItemPositionHasChanged && OnMovedCallback)
        {
            OnMovedCallback(NodeId, value.toPointF());
        }
        return QGraphicsRectItem::itemChange(change, value);
    }

    void mousePressEvent(QGraphicsSceneMouseEvent* event) override
    {
        if (OnSelectedCallback)
        {
            OnSelectedCallback(NodeId);
        }
        QGraphicsRectItem::mousePressEvent(event);
    }
};

// ============================================================================
// FlowGraphWidget 实现
// ============================================================================

FlowGraphWidget::FlowGraphWidget(QWidget* parent)
    : QWidget(parent)
{
    InitUi();
}

void FlowGraphWidget::InitUi()
{
    setMinimumWidth(0);
    setMaximumWidth(QWIDGETSIZE_MAX);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(4, 3, 4, 3);
    mainLayout->setSpacing(3);

    // 顶部操作工具栏 + 提示条合并同行节省垂直空间（tip 不限制最小宽度，防止阻碍右侧图像放大）
    auto* toolLayout = new QHBoxLayout();
    toolLayout->setSpacing(4);

    auto* btnRun = new QPushButton("▶ 运行流程", this);
    btnRun->setToolTip("执行整张 DAG 算法流程图 (F5)");
    btnRun->setStyleSheet("background-color: #2e7d32; color: white; font-weight: bold; padding: 3px 9px;");
    connect(btnRun, &QPushButton::clicked, this, &FlowGraphWidget::RunFlowRequested);

    auto* btnLayout = new QPushButton("⚡ 自动排版", this);
    btnLayout->setToolTip("按当前流向和拓扑层次自动整理节点坐标");
    btnLayout->setStyleSheet("padding: 3px 8px;");
    connect(btnLayout, &QPushButton::clicked, this, &FlowGraphWidget::OnAutoLayoutClicked);

    _comboOrientation = new QComboBox(this);
    _comboOrientation->addItem("↔ 水平流程", static_cast<int>(FlowOrientation::Horizontal));
    _comboOrientation->addItem("↕ 纵向流程", static_cast<int>(FlowOrientation::Vertical));
    _comboOrientation->setToolTip("切换流程图延伸方向（↔ 水平从左到右 / ↕ 纵向从上到下）");
    connect(_comboOrientation, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (!_graph || idx < 0)
        {
            return;
        }
        FlowOrientation target = static_cast<FlowOrientation>(_comboOrientation->itemData(idx).toInt());
        if (_graph->GetOrientation() != target)
        {
            _graph->SetOrientation(target, true);
            emit GraphModified();
        }
    });

    auto* btnDemo = new QPushButton("📌 标准模板", this);
    btnDemo->setToolTip("一键构建类 VisionMaster 标准流程：图像源 → 模板定位 → 识别ROI检测 → 终审 OK/NG");
    btnDemo->setStyleSheet("padding: 3px 8px;");
    connect(btnDemo, &QPushButton::clicked, this, &FlowGraphWidget::LoadStandardVisionMasterDemo);

    auto* btnDel = new QPushButton("删除", this);
    btnDel->setToolTip("删除当前选中的节点或连线 (Delete)");
    btnDel->setStyleSheet("padding: 3px 8px;");
    connect(btnDel, &QPushButton::clicked, this, &FlowGraphWidget::OnDeleteSelectedClicked);

    auto* btnClear = new QPushButton("清空", this);
    btnClear->setToolTip("清空当前流程图全部节点与连线");
    btnClear->setStyleSheet("padding: 3px 8px;");
    connect(btnClear, &QPushButton::clicked, this, &FlowGraphWidget::OnClearClicked);

    auto* tip = new QLabel("💡 双击算子自动连上一节点 | 拖拽添加需手动连线（支持双向拖端口）| 右键/双击调参", this);
    tip->setStyleSheet("color: #9aa5b1; font-size: 11px;");
    tip->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    tip->setMinimumWidth(0);

    toolLayout->addWidget(btnRun);
    toolLayout->addWidget(btnLayout);
    toolLayout->addWidget(_comboOrientation);
    toolLayout->addWidget(btnDemo);
    toolLayout->addSpacing(6);
    toolLayout->addWidget(tip, 1);
    toolLayout->addWidget(btnDel);
    toolLayout->addWidget(btnClear);
    mainLayout->addLayout(toolLayout);

    // 全幅流程图画布（支持从算子库拖放节点）
    setAcceptDrops(true);
    _scene = new QGraphicsScene(this);
    _scene->setSceneRect(0, 0, 1200, 700);

    _view = new QGraphicsView(_scene, this);
    _view->setRenderHint(QPainter::Antialiasing, true);
    _view->setDragMode(QGraphicsView::ScrollHandDrag);
    _view->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    _view->setBackgroundBrush(QBrush(QColor(26, 28, 32)));
    _view->setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    _view->setAcceptDrops(true);
    _view->viewport()->setAcceptDrops(true);
    _view->viewport()->installEventFilter(this);
    _view->setMouseTracking(true);

    mainLayout->addWidget(_view, 1);
}

void FlowGraphWidget::SetFlowGraph(FlowGraph* graph)
{
    if (_graph == graph)
    {
        return;
    }
    _graph = graph;
    if (_graph)
    {
        connect(_graph, &FlowGraph::GraphChanged, this, &FlowGraphWidget::RefreshGraph);
        connect(_graph, &FlowGraph::ExecutionCompleted, this, [this](double) {
            RefreshGraph();
        });
    }
    RefreshGraph();
}

void FlowGraphWidget::RefreshGraph()
{
    if (_isRefreshing)
    {
        return;
    }
    _isRefreshing = true;
    RebuildScene();
    if (_pendingEnsureVisible && !_selectedNodeId.isEmpty())
    {
        EnsureVisibleNode(_selectedNodeId);
        _pendingEnsureVisible = false;
    }
    _isRefreshing = false;
}

void FlowGraphWidget::RebuildScene()
{
    _tempWireItem = nullptr;
    _wireStartPort = nullptr;
    _isWiring = false;
    _nodeItems.clear();
    _edgeItems.clear();
    _scene->clear();

    if (!_graph)
    {
        return;
    }

    const FlowOrientation orient = _graph->GetOrientation();
    if (_comboOrientation)
    {
        QSignalBlocker blocker(_comboOrientation);
        int idx = _comboOrientation->findData(static_cast<int>(orient));
        if (idx >= 0)
        {
            _comboOrientation->setCurrentIndex(idx);
        }
    }

    for (const auto& gn : _graph->GetNodes())
    {
        if (!gn || !gn->Node)
        {
            continue;
        }
        bool isSel = (_selectedNodeId == QString::fromStdString(gn->Id));
        auto* item = new FlowNodeItem(
            gn.get(),
            isSel,
            orient,
            [this](const QString& nId, const QPointF& pos) {
                HandleNodeMoved(nId, pos);
            },
            [this](const QString& nId) {
                SelectNode(nId);
            });
        item->setSelected(isSel);
        _scene->addItem(item);
        _nodeItems[QString::fromStdString(gn->Id)] = item;
    }

    for (const auto& edge : _graph->GetEdges())
    {
        FlowNodeItem* srcItem = _nodeItems.value(QString::fromStdString(edge.SourceNodeId), nullptr);
        FlowNodeItem* dstItem = _nodeItems.value(QString::fromStdString(edge.TargetNodeId), nullptr);
        if (!srcItem || !dstItem)
        {
            continue;
        }
        FlowPortItem* srcPort = srcItem->OutputPortItems.value(QString::fromStdString(edge.SourcePort), nullptr);
        FlowPortItem* dstPort = dstItem->InputPortItems.value(QString::fromStdString(edge.TargetPort), nullptr);
        if (!srcPort || !dstPort)
        {
            continue;
        }
        auto* edgeItem = new FlowEdgeItem(QString::fromStdString(edge.Id), srcPort, dstPort, orient);
        _scene->addItem(edgeItem);
        _edgeItems.push_back(edgeItem);
    }

    UpdateSceneBounds();
}

void FlowGraphWidget::UpdateSceneBounds()
{
    QRectF baseRect(0.0, 0.0, 1100.0, 620.0);
    QRectF itemsRect = _scene->itemsBoundingRect();
    if (!itemsRect.isEmpty())
    {
        baseRect = baseRect.united(itemsRect.adjusted(-120.0, -120.0, 220.0, 180.0));
    }
    _scene->setSceneRect(baseRect);
}

void FlowGraphWidget::EnsureVisibleNode(const QString& nodeId)
{
    if (auto* nodeItem = _nodeItems.value(nodeId, nullptr))
    {
        _view->ensureVisible(nodeItem, 80, 60);
    }
}

void FlowGraphWidget::AutoConnectCompatiblePorts(const std::string& srcNodeId, const std::string& dstNodeId)
{
    if (!_graph || srcNodeId.empty() || dstNodeId.empty() || srcNodeId == dstNodeId)
    {
        return;
    }
    const FlowGraphNode* srcGn = _graph->FindNode(srcNodeId);
    const FlowGraphNode* dstGn = _graph->FindNode(dstNodeId);
    if (!srcGn || !srcGn->Node || !dstGn || !dstGn->Node)
    {
        return;
    }

    bool connectedImage = false;
    for (const auto& sp : srcGn->Node->GetOutputPorts())
    {
        for (const auto& dp : dstGn->Node->GetInputPorts())
        {
            if (sp.Type == dp.Type)
            {
                if (sp.Type == PortDataType::Image && connectedImage)
                {
                    continue;
                }
                std::string err;
                if (!_graph->AddEdge(srcNodeId, sp.Name, dstNodeId, dp.Name, err).empty())
                {
                    if (sp.Type == PortDataType::Image)
                    {
                        connectedImage = true;
                    }
                    break;
                }
            }
        }
    }
}

void FlowGraphWidget::UpdateEdgesGeometry()
{
    for (auto* edgeItem : _edgeItems)
    {
        if (edgeItem)
        {
            edgeItem->UpdatePath();
        }
    }
    UpdateSceneBounds();
}

void FlowGraphWidget::HandleNodeMoved(const QString& nodeId, const QPointF& newPos)
{
    if (_graph && !_isRefreshing)
    {
        _graph->SetNodePosition(nodeId.toStdString(), newPos);
        UpdateEdgesGeometry();
    }
}

void FlowGraphWidget::SelectNode(const QString& nodeId)
{
    _selectedNodeId = nodeId;
    for (auto it = _nodeItems.begin(); it != _nodeItems.end(); ++it)
    {
        bool sel = (it.key() == nodeId);
        it.value()->setSelected(sel);
        if (const FlowGraphNode* gn = _graph ? _graph->FindNode(it.key().toStdString()) : nullptr)
        {
            it.value()->setPen(QPen(GetVerdictBorderColor(gn->LastOutput.Verdict, sel, gn->Enabled), sel ? 2.6 : 1.6));
        }
    }
    emit NodeSelected(nodeId);
}

std::string FlowGraphWidget::FindAutoConnectAnchorId(const IFlowNode* newNode) const
{
    if (!_graph || !newNode)
    {
        return "";
    }

    auto hasCompatiblePort = [newNode](const FlowGraphNode* srcGn) {
        if (!srcGn || !srcGn->Node)
        {
            return false;
        }
        for (const auto& sp : srcGn->Node->GetOutputPorts())
        {
            for (const auto& dp : newNode->GetInputPorts())
            {
                if (FlowGraph::ArePortTypesCompatible(sp.Type, dp.Type))
                {
                    return true;
                }
            }
        }
        return false;
    };

    if (!_selectedNodeId.isEmpty())
    {
        const FlowGraphNode* selGn = _graph->FindNode(_selectedNodeId.toStdString());
        if (hasCompatiblePort(selGn))
        {
            return selGn->Id;
        }
    }

    const auto& nodes = _graph->GetNodes();
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
    {
        if (*it && hasCompatiblePort(it->get()))
        {
            return (*it)->Id;
        }
    }
    return "";
}

QString FlowGraphWidget::AddNodeWithAutoConnect(const QString& typeName)
{
    if (!_graph)
    {
        return "";
    }

    auto node = FlowNodeRegistry::Instance().Create(typeName.toStdString());
    if (!node)
    {
        return "";
    }

    const FlowOrientation orient = _graph->GetOrientation();
    if (_graph->GetNodeCount() == 0 && typeName != "ImageSource")
    {
        auto srcNode = FlowNodeRegistry::Instance().Create("ImageSource");
        if (srcNode)
        {
            const QPointF firstPos = (orient == FlowOrientation::Vertical) ? QPointF(80.0, 40.0) : QPointF(40.0, 90.0);
            std::string srcId = _graph->AddNode(std::move(srcNode), firstPos);
            _selectedNodeId = QString::fromStdString(srcId);
        }
    }

    const std::string anchorId = FindAutoConnectAnchorId(node.get());
    const FlowGraphNode* posAnchor = _graph->FindNode(anchorId);
    if (!posAnchor && !_selectedNodeId.isEmpty())
    {
        posAnchor = _graph->FindNode(_selectedNodeId.toStdString());
    }
    if (!posAnchor && !_graph->GetNodes().empty())
    {
        posAnchor = _graph->GetNodes().back().get();
    }

    QPointF newPos = (orient == FlowOrientation::Vertical) ? QPointF(80.0, 40.0) : QPointF(40.0, 90.0);
    if (posAnchor)
    {
        newPos = (orient == FlowOrientation::Vertical)
                     ? (posAnchor->Position + QPointF(0.0, 148.0))
                     : (posAnchor->Position + QPointF(265.0, 0.0));
    }

    // 避免与现有节点重叠：水平流程向下方错行，纵向流程向右侧分栏
    const auto& existingNodes = _graph->GetNodes();
    bool hasCollision = true;
    int guard = 0;
    while (hasCollision && guard < 20)
    {
        hasCollision = false;
        for (const auto& n : existingNodes)
        {
            if (n && std::abs(n->Position.x() - newPos.x()) < 220.0 &&
                std::abs(n->Position.y() - newPos.y()) < 105.0)
            {
                if (orient == FlowOrientation::Vertical)
                {
                    newPos.rx() += 300.0;
                }
                else
                {
                    newPos.ry() += 115.0;
                }
                hasCollision = true;
                break;
            }
        }
        guard++;
    }

    std::string newId = _graph->AddNode(std::move(node), newPos);
    if (!anchorId.empty())
    {
        AutoConnectCompatiblePorts(anchorId, newId);
        Logger::Info("FlowGraphWidget", "双击添加算子 [" + typeName.toStdString() + "] 并自动连接前置节点 [" + anchorId + "]");
    }
    else
    {
        Logger::Info("FlowGraphWidget", "双击添加独立算子 [" + typeName.toStdString() + "]");
    }

    QString qNewId = QString::fromStdString(newId);
    _pendingEnsureVisible = true;
    SelectNode(qNewId);
    EnsureVisibleNode(qNewId);
    emit GraphModified();
    return qNewId;
}

QString FlowGraphWidget::AddNodeAtPosition(const QString& typeName, const QPointF& scenePos)
{
    if (!_graph)
    {
        return "";
    }

    auto node = FlowNodeRegistry::Instance().Create(typeName.toStdString());
    if (!node)
    {
        return "";
    }

    // 拖拽添加仅将新节点放置于目标坐标，不自动连线，交由用户手动连接端口
    const double cardW = ComputeNodeCardWidth(node.get(), _graph->GetOrientation());
    QPointF nodeTopLeft(std::max(10.0, scenePos.x() - cardW * 0.5), std::max(10.0, scenePos.y() - 25.0));
    std::string newId = _graph->AddNode(std::move(node), nodeTopLeft);

    QString qNewId = QString::fromStdString(newId);
    _pendingEnsureVisible = true;
    SelectNode(qNewId);
    EnsureVisibleNode(qNewId);
    Logger::Info("FlowGraphWidget", "拖拽添加节点 [" + typeName.toStdString() + "]（待用户手动连线）");
    emit GraphModified();
    return qNewId;
}

FlowPortItem* FlowGraphWidget::FindCompatibleTargetPortAt(const QPointF& scenePos, FlowPortItem* startPort) const
{
    if (!startPort || !_graph)
    {
        return nullptr;
    }

    for (auto* item : _scene->items(QRectF(scenePos.x() - 12, scenePos.y() - 12, 24, 24)))
    {
        auto* port = dynamic_cast<FlowPortItem*>(item);
        if (!port || port == startPort || port->NodeId == startPort->NodeId)
        {
            continue;
        }
        if (startPort->IsOutput && !port->IsOutput)
        {
            std::string reason;
            if (_graph->CanConnect(startPort->NodeId.toStdString(), startPort->PortName.toStdString(),
                                   port->NodeId.toStdString(), port->PortName.toStdString(), reason))
            {
                return port;
            }
        }
        else if (!startPort->IsOutput && port->IsOutput)
        {
            std::string reason;
            if (_graph->CanConnect(port->NodeId.toStdString(), port->PortName.toStdString(),
                                   startPort->NodeId.toStdString(), startPort->PortName.toStdString(), reason))
            {
                return port;
            }
        }
    }
    return nullptr;
}

void FlowGraphWidget::FinishWiringAt(const QPointF& scenePos)
{
    if (_tempWireItem)
    {
        _scene->removeItem(_tempWireItem);
        delete _tempWireItem;
        _tempWireItem = nullptr;
    }

    if (_wireStartPort && _graph)
    {
        FlowPortItem* targetPort = FindCompatibleTargetPortAt(scenePos, _wireStartPort);
        if (targetPort)
        {
            FlowPortItem* srcPort = _wireStartPort->IsOutput ? _wireStartPort : targetPort;
            FlowPortItem* dstPort = _wireStartPort->IsOutput ? targetPort : _wireStartPort;
            std::string err;
            if (_graph->AddEdge(srcPort->NodeId.toStdString(), srcPort->PortName.toStdString(),
                                dstPort->NodeId.toStdString(), dstPort->PortName.toStdString(), err).empty())
            {
                QMessageBox::warning(this, "连线无效", QString::fromStdString(err));
            }
            else
            {
                Logger::Info(
                    "FlowGraphWidget",
                    "手动连线: " + srcPort->NodeId.toStdString() + "." + srcPort->PortName.toStdString() +
                        " -> " + dstPort->NodeId.toStdString() + "." + dstPort->PortName.toStdString());
                emit GraphModified();
                emit RunFlowRequested();
            }
        }
    }

    _isWiring = false;
    _wireStartPort = nullptr;
    _view->setDragMode(QGraphicsView::ScrollHandDrag);
}

bool FlowGraphWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == _view->viewport())
    {
        if (event->type() == QEvent::DragEnter)
        {
            auto* de = static_cast<QDragEnterEvent*>(event);
            if (de->mimeData()->hasFormat("application/x-visionstudio-operator"))
            {
                de->acceptProposedAction();
                return true;
            }
        }
        if (event->type() == QEvent::DragMove)
        {
            auto* de = static_cast<QDragMoveEvent*>(event);
            if (de->mimeData()->hasFormat("application/x-visionstudio-operator"))
            {
                de->acceptProposedAction();
                return true;
            }
        }
        if (event->type() == QEvent::Drop)
        {
            auto* de = static_cast<QDropEvent*>(event);
            if (de->mimeData()->hasFormat("application/x-visionstudio-operator"))
            {
                QString opName = QString::fromUtf8(de->mimeData()->data("application/x-visionstudio-operator"));
                QPointF scenePos = _view->mapToScene(de->position().toPoint());
                AddNodeAtPosition(opName, scenePos);
                de->acceptProposedAction();
                return true;
            }
        }
        if (event->type() == QEvent::Wheel)
        {
            auto* wheel = static_cast<QWheelEvent*>(event);
            double factor = (wheel->angleDelta().y() > 0) ? 1.12 : (1.0 / 1.12);
            _view->scale(factor, factor);
            return true;
        }
        if (event->type() == QEvent::MouseButtonDblClick)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton)
            {
                QPointF scenePos = _view->mapToScene(me->pos());
                for (auto* item : _scene->items(scenePos))
                {
                    QGraphicsItem* cur = item;
                    while (cur && !dynamic_cast<FlowNodeItem*>(cur))
                    {
                        cur = cur->parentItem();
                    }
                    if (auto* nodeItem = dynamic_cast<FlowNodeItem*>(cur))
                    {
                        SelectNode(nodeItem->NodeId);
                        emit NodeEditRequested(nodeItem->NodeId);
                        return true;
                    }
                }
            }
        }
        if (event->type() == QEvent::MouseButtonPress)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            QPointF scenePos = _view->mapToScene(me->pos());
            if (me->button() == Qt::LeftButton)
            {
                for (auto* item : _scene->items(QRectF(scenePos.x() - 10, scenePos.y() - 10, 20, 20)))
                {
                    if (auto* port = dynamic_cast<FlowPortItem*>(item))
                    {
                        _isWiring = true;
                        _wireStartPort = port;
                        _view->setDragMode(QGraphicsView::NoDrag);

                        _tempWireItem = new QGraphicsPathItem();
                        QColor c(QString::fromStdString(PortDataTypeToColorHex(port->DataType)));
                        _tempWireItem->setPen(QPen(c, 2.4, Qt::DashLine, Qt::RoundCap));
                        _tempWireItem->setZValue(10);
                        _scene->addItem(_tempWireItem);
                        return true;
                    }
                }
            }
            else if (me->button() == Qt::RightButton)
            {
                for (auto* item : _scene->items(scenePos))
                {
                    QGraphicsItem* cur = item;
                    while (cur && !dynamic_cast<FlowNodeItem*>(cur))
                    {
                        cur = cur->parentItem();
                    }
                    if (auto* nodeItem = dynamic_cast<FlowNodeItem*>(cur))
                    {
                        SelectNode(nodeItem->NodeId);
                        ShowNodeContextMenu(nodeItem->NodeId, me->globalPosition().toPoint());
                        return true;
                    }
                    if (auto* edgeItem = dynamic_cast<FlowEdgeItem*>(item))
                    {
                        QMenu menu(this);
                        QAction* actDel = menu.addAction("✂️ 断开此连线");
                        if (menu.exec(me->globalPosition().toPoint()) == actDel && _graph)
                        {
                            _graph->RemoveEdge(edgeItem->EdgeId.toStdString());
                            Logger::Info("FlowGraphWidget", "用户手动断开连线: " + edgeItem->EdgeId.toStdString());
                            emit GraphModified();
                            emit RunFlowRequested();
                        }
                        return true;
                    }
                }
            }
        }
        else if (event->type() == QEvent::MouseMove && _isWiring && _wireStartPort && _tempWireItem)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            QPointF p1 = _wireStartPort->scenePos();
            QPointF p2 = _view->mapToScene(me->pos());
            const FlowOrientation orient = _graph ? _graph->GetOrientation() : FlowOrientation::Horizontal;
            QPainterPath path(p1);
            if (orient == FlowOrientation::Vertical)
            {
                double dy = std::max(40.0, std::abs(p2.y() - p1.y()) * 0.55);
                if (_wireStartPort->IsOutput)
                {
                    path.cubicTo(p1 + QPointF(0.0, dy), p2 - QPointF(0.0, dy), p2);
                }
                else
                {
                    path.cubicTo(p1 - QPointF(0.0, dy), p2 + QPointF(0.0, dy), p2);
                }
            }
            else
            {
                double dx = std::max(40.0, std::abs(p2.x() - p1.x()) * 0.55);
                if (_wireStartPort->IsOutput)
                {
                    path.cubicTo(p1 + QPointF(dx, 0), p2 - QPointF(dx, 0), p2);
                }
                else
                {
                    path.cubicTo(p1 - QPointF(dx, 0), p2 + QPointF(dx, 0), p2);
                }
            }
            _tempWireItem->setPath(path);
            return true;
        }
        else if (event->type() == QEvent::MouseButtonRelease && _isWiring)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            FinishWiringAt(_view->mapToScene(me->pos()));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FlowGraphWidget::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)
    {
        OnDeleteSelectedClicked();
        return;
    }
    QWidget::keyPressEvent(event);
}

void FlowGraphWidget::ShowNodeContextMenu(const QString& nodeId, const QPoint& globalPos)
{
    if (!_graph)
    {
        return;
    }
    FlowGraphNode* gn = _graph->FindNode(nodeId.toStdString());
    if (!gn)
    {
        return;
    }

    QMenu menu(this);
    QAction* actEdit = menu.addAction("⚙️ 编辑参数与 ROI...");
    QFont boldFont = actEdit->font();
    boldFont.setBold(true);
    actEdit->setFont(boldFont);
    menu.setDefaultAction(actEdit);

    menu.addSeparator();
    QAction* actRun = menu.addAction("▶ 立即运行流程图");
    QAction* actToggle = menu.addAction(gn->Enabled ? "⏸ 禁用此节点 (旁路)" : "▶ 启用此节点");
    menu.addSeparator();
    QAction* actDelete = menu.addAction("🗑️ 删除此节点");

    QAction* chosen = menu.exec(globalPos);
    if (chosen == actEdit)
    {
        emit NodeEditRequested(nodeId);
    }
    else if (chosen == actRun)
    {
        emit RunFlowRequested();
    }
    else if (chosen == actToggle)
    {
        _graph->SetNodeEnabled(nodeId.toStdString(), !gn->Enabled);
        emit GraphModified();
        emit RunFlowRequested();
    }
    else if (chosen == actDelete)
    {
        const QString fallbackId = FindFallbackNodeAfterRemoval(*_graph, { nodeId.toStdString() });
        if (_selectedNodeId == nodeId)
        {
            _selectedNodeId = fallbackId;
        }
        _graph->RemoveNode(nodeId.toStdString());
        SelectNode(_selectedNodeId);
        emit GraphModified();
        emit RunFlowRequested();
    }
}

void FlowGraphWidget::OnAutoLayoutClicked()
{
    if (_graph)
    {
        _graph->AutoLayout();
    }
}

void FlowGraphWidget::OnDeleteSelectedClicked()
{
    if (!_graph)
    {
        return;
    }

    std::vector<std::string> nodeIdsToRemove;
    std::vector<std::string> edgeIdsToRemove;
    for (auto* item : _scene->selectedItems())
    {
        if (auto* edgeItem = dynamic_cast<FlowEdgeItem*>(item))
        {
            edgeIdsToRemove.push_back(edgeItem->EdgeId.toStdString());
        }
        else if (auto* nodeItem = dynamic_cast<FlowNodeItem*>(item))
        {
            nodeIdsToRemove.push_back(nodeItem->NodeId.toStdString());
        }
    }

    if (nodeIdsToRemove.empty() && edgeIdsToRemove.empty() && !_selectedNodeId.isEmpty())
    {
        nodeIdsToRemove.push_back(_selectedNodeId.toStdString());
    }

    if (nodeIdsToRemove.empty() && edgeIdsToRemove.empty())
    {
        return;
    }

    bool selectionRemoved = false;
    QString fallbackId = _selectedNodeId;
    if (!nodeIdsToRemove.empty())
    {
        for (const auto& id : nodeIdsToRemove)
        {
            if (id == _selectedNodeId.toStdString())
            {
                selectionRemoved = true;
                break;
            }
        }
        if (selectionRemoved)
        {
            fallbackId = FindFallbackNodeAfterRemoval(*_graph, nodeIdsToRemove);
        }
    }

    bool removedAny = false;
    for (const auto& edgeId : edgeIdsToRemove)
    {
        if (_graph->RemoveEdge(edgeId))
        {
            removedAny = true;
        }
    }

    if (selectionRemoved)
    {
        _selectedNodeId = fallbackId;
    }

    for (const auto& nodeId : nodeIdsToRemove)
    {
        if (_graph->RemoveNode(nodeId))
        {
            removedAny = true;
        }
    }

    if (removedAny)
    {
        SelectNode(_selectedNodeId);
        emit GraphModified();
        emit RunFlowRequested();
    }
}

void FlowGraphWidget::OnClearClicked()
{
    if (!_graph || _graph->GetNodeCount() == 0)
    {
        return;
    }
    if (QMessageBox::question(this, "确认清空", "确定清空当前算法流程图中的所有节点与连线？") == QMessageBox::Yes)
    {
        _selectedNodeId.clear();
        _graph->Clear();
        emit NodeSelected("");
        emit GraphModified();
        emit RunFlowRequested();
    }
}

void FlowGraphWidget::LoadStandardVisionMasterDemo()
{
    if (!_graph)
    {
        return;
    }
    _graph->Clear();

    auto src = FlowNodeRegistry::Instance().Create("ImageSource");
    auto loc = FlowNodeRegistry::Instance().Create("TemplateLocate");
    auto cond = FlowNodeRegistry::Instance().Create("ConditionBranch");
    auto blob = FlowNodeRegistry::Instance().Create("BlobInspection");
    auto defect = FlowNodeRegistry::Instance().Create("SurfaceDefectInspection");
    auto gate = FlowNodeRegistry::Instance().Create("LogicGate");
    auto verdict = FlowNodeRegistry::Instance().Create("FinalVerdict");

    if (!src || !loc || !cond || !blob || !defect || !gate || !verdict)
    {
        return;
    }

    RoiRegion locRoi;
    locRoi.Id = "loc_1";
    locRoi.Name = "定位ROI_基准靶标";
    locRoi.Role = RoiRole::Locating;
    locRoi.Shape = RoiShapeType::Rectangle;
    locRoi.Center = cv::Point2d(400.0, 135.0);
    locRoi.Width = 240.0;
    locRoi.Height = 200.0;
    loc->SetRois({ locRoi });
    loc->SetParameter("tplX", 335);
    loc->SetParameter("tplY", 70);
    loc->SetParameter("tplW", 130);
    loc->SetParameter("tplH", 130);

    RoiRegion blobRoi;
    blobRoi.Id = "insp_blob";
    blobRoi.Name = "识别ROI_瓶盖计数区";
    blobRoi.Role = RoiRole::Inspection;
    blobRoi.Shape = RoiShapeType::Rectangle;
    blobRoi.Center = cv::Point2d(455.0, 405.0);
    blobRoi.Width = 310.0;
    blobRoi.Height = 210.0;
    blobRoi.BindToFixture = true;
    blob->SetRois({ blobRoi });
    blob->SetParameter("expectedMinCount", 12);
    blob->SetParameter("expectedMaxCount", 12);

    RoiRegion defectRoi;
    defectRoi.Id = "insp_def";
    defectRoi.Name = "识别ROI_矩形表面";
    defectRoi.Role = RoiRole::Inspection;
    defectRoi.Shape = RoiShapeType::Rectangle;
    defectRoi.Center = cv::Point2d(150.0, 135.0);
    defectRoi.Width = 180.0;
    defectRoi.Height = 130.0;
    defectRoi.BindToFixture = true;
    defect->SetRois({ defectRoi });

    std::string idSrc = _graph->AddNode(std::move(src), QPointF(30, 100));
    std::string idLoc = _graph->AddNode(std::move(loc), QPointF(280, 100));
    std::string idCond = _graph->AddNode(std::move(cond), QPointF(530, 100));
    std::string idBlob = _graph->AddNode(std::move(blob), QPointF(785, 25));
    std::string idDef = _graph->AddNode(std::move(defect), QPointF(785, 210));
    std::string idGate = _graph->AddNode(std::move(gate), QPointF(1050, 100));
    std::string idVerdict = _graph->AddNode(std::move(verdict), QPointF(1300, 100));

    std::string err;
    _graph->AddEdge(idSrc, "out", idLoc, "in", err);
    _graph->AddEdge(idLoc, "fixture", idBlob, "fixture", err);
    _graph->AddEdge(idLoc, "fixture", idDef, "fixture", err);
    _graph->AddEdge(idLoc, "found", idCond, "condition", err);
    _graph->AddEdge(idLoc, "out", idCond, "in", err);

    _graph->AddEdge(idSrc, "out", idBlob, "in", err);
    _graph->AddEdge(idSrc, "out", idDef, "in", err);
    _graph->AddEdge(idCond, "trueOut", idVerdict, "in", err);

    _graph->AddEdge(idBlob, "passed", idGate, "in1", err);
    _graph->AddEdge(idDef, "passed", idGate, "in2", err);

    _graph->AddEdge(idGate, "passed", idVerdict, "judge1", err);
    _graph->AddEdge(idLoc, "found", idVerdict, "judge2", err);
    _graph->AddEdge(idBlob, "detections", idVerdict, "detections", err);
    _graph->AddEdge(idDef, "detections", idVerdict, "detections", err);

    if (_graph->GetOrientation() == FlowOrientation::Vertical)
    {
        _graph->AutoLayout();
        _view->centerOn(340.0, 320.0);
    }
    else
    {
        _view->centerOn(480.0, 150.0);
    }
    SelectNode(QString::fromStdString(idVerdict));
    Logger::Info("FlowGraphWidget", "已加载标准 VisionMaster 定位+多ROI质检演示流程图");
    emit GraphModified();
    emit RunFlowRequested();
}
