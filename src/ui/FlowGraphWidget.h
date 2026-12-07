#pragma once

#include "../bll/FlowGraph.h"
#include <QComboBox>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QMap>
#include <QWidget>

class FlowPortItem;
class FlowNodeItem;
class FlowEdgeItem;

/**
 * @brief 类 VisionMaster 可视化 DAG 流程图编辑控件 (UI 表现层)
 *
 * 支持节点拖拽、强类型多端口拖拽连线、点击节点切换主视口预览、
 * 右键/双击打开参数与 ROI 编辑弹窗，以及自动拓扑排版。
 */
class FlowGraphWidget : public QWidget
{
    Q_OBJECT

public:
    explicit FlowGraphWidget(QWidget* parent = nullptr);
    ~FlowGraphWidget() override = default;

    /**
     * @brief 绑定底层 DAG 调度图模型
     * @param graph FlowGraph 指针
     */
    void SetFlowGraph(FlowGraph* graph);

    /**
     * @brief 根据给定类型名在画布合适位置添加节点并尝试与当前选中节点智能连线
     * @param typeName 节点英文标识名
     * @return 新创建节点 ID
     */
    QString AddNodeWithAutoConnect(const QString& typeName);

    /**
     * @brief 在指定场景坐标处拖拽放下添加新节点
     * @param typeName 节点英文标识名
     * @param scenePos 画布场景坐标
     * @return 新创建节点 ID
     */
    QString AddNodeAtPosition(const QString& typeName, const QPointF& scenePos);

    /**
     * @brief 选中并高亮指定节点，同时触发预览切换
     * @param nodeId 节点 ID
     */
    void SelectNode(const QString& nodeId);

    /**
     * @brief 获取当前选中节点 ID
     * @return 节点 ID；无选中返回空字符串
     */
    QString GetSelectedNodeId() const { return _selectedNodeId; }

public slots:
    /**
     * @brief 从 FlowGraph 模型全量刷新画布图元
     */
    void RefreshGraph();

    /**
     * @brief 加载一套“图像源 -> 模板定位 -> 识别ROI缺陷检测 -> 终审OK/NG”标准演示流程图
     */
    void LoadStandardVisionMasterDemo();

signals:
    void NodeSelected(const QString& nodeId);
    void NodeEditRequested(const QString& nodeId);
    void RunFlowRequested();
    void GraphModified();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private slots:
    void OnAutoLayoutClicked();
    void OnDeleteSelectedClicked();
    void OnClearClicked();

private:
    FlowGraph* _graph = nullptr;
    QGraphicsScene* _scene = nullptr;
    QGraphicsView* _view = nullptr;
    QComboBox* _comboOrientation = nullptr;

    QString _selectedNodeId;
    bool _isRefreshing = false;
    bool _pendingEnsureVisible = false;

    // 拖拽连线交互状态
    bool _isWiring = false;
    FlowPortItem* _wireStartPort = nullptr;
    QGraphicsPathItem* _tempWireItem = nullptr;

    QMap<QString, FlowNodeItem*> _nodeItems;
    std::vector<FlowEdgeItem*> _edgeItems;

    void InitUi();
    void RebuildScene();
    void UpdateSceneBounds();
    void UpdateEdgesGeometry();
    void AutoConnectCompatiblePorts(const std::string& srcNodeId, const std::string& dstNodeId);
    std::string FindAutoConnectAnchorId(const IFlowNode* newNode) const;
    void EnsureVisibleNode(const QString& nodeId);
    void FinishWiringAt(const QPointF& scenePos);
    FlowPortItem* FindCompatibleTargetPortAt(const QPointF& scenePos, FlowPortItem* startPort) const;
    void HandleNodeMoved(const QString& nodeId, const QPointF& newPos);
    void ShowNodeContextMenu(const QString& nodeId, const QPoint& globalPos);
};
