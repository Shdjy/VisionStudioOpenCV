#pragma once

#include "../core/IFlowNode.h"
#include "PipelineManager.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief 流程图排布与流向方向
 */
enum class FlowOrientation
{
    Horizontal = 0, // 从左到右水平扩展（默认，左输入右输出）
    Vertical = 1    // 从上到下纵向扩展（上输入下输出）
};

/**
 * @brief 流程图有向连接边数据结构
 */
struct FlowEdge
{
    std::string Id;
    std::string SourceNodeId;
    std::string SourcePort;
    std::string TargetNodeId;
    std::string TargetPort;

    QJsonObject ToJson() const;
    static FlowEdge FromJson(const QJsonObject& obj);
};

/**
 * @brief 流程图中的单个节点实例及运行时缓存
 */
struct FlowGraphNode
{
    std::string Id;
    std::string CustomLabel;
    std::unique_ptr<IFlowNode> Node;
    QPointF Position{ 0.0, 0.0 };
    bool Enabled = true;
    bool IsDirty = true;

    double LastTimeMs = 0.0;
    bool LastExecuted = false;
    std::string LastError;
    FlowNodeOutput LastOutput;

    FlowGraphNode() = default;
    FlowGraphNode(FlowGraphNode&&) noexcept = default;
    FlowGraphNode& operator=(FlowGraphNode&&) noexcept = default;
    FlowGraphNode(const FlowGraphNode&) = delete;
    FlowGraphNode& operator=(const FlowGraphNode&) = delete;
};

/**
 * @brief 单节点执行指标记录
 */
struct FlowNodeMetric
{
    std::string NodeId;
    std::string TypeName;
    std::string DisplayName;
    double DurationMs = 0.0;
    NodeVerdictStatus Verdict = NodeVerdictStatus::Neutral;
    std::string VerdictReason;
    std::string ErrorMessage;
};

/**
 * @brief 整张 DAG 流程图一次执行的完整汇总结果
 */
struct FlowExecutionSummary
{
    bool Success = true;                                  // 是否无运行异常
    NodeVerdictStatus GlobalVerdict = NodeVerdictStatus::Neutral; // 最终业务判定 (Pass / Fail / Neutral)
    std::vector<std::string> VerdictReasons;              // 判定原因汇总
    double TotalDurationMs = 0.0;                         // 总耗时
    int ExecutedCount = 0;                                // 实际执行节点数
    int SkippedCount = 0;                                 // 跳过节点数（禁用或条件分支未命中）
    std::string FailedNodeId;                             // 运行报错节点 ID
    std::string ErrorMessage;                             // 异常信息
    cv::Mat EffectiveSourceImage;                         // 实际生效的流程输入源图像（含外部图像源节点加载结果）
    cv::Mat FinalPreviewImage;                            // 终审节点或最后活跃节点输出图
    FlowInspectionPayload AggregatedPayload;              // 全流程汇总的目标/缺陷/测量结果
    std::vector<FlowNodeMetric> NodeMetrics;              // 各节点耗时与状态明细
};

/**
 * @brief 类 VisionMaster DAG 流程图调度引擎 (BLL)
 *
 * 负责维护多端口节点图、合法性校验（环路与端口类型检查）、拓扑排序、
 * 条件分支激活跳过、增量脏标记传播与线程安全的整图执行。
 */
class FlowGraph : public QObject
{
    Q_OBJECT

public:
    explicit FlowGraph(QObject* parent = nullptr);
    ~FlowGraph() override = default;

    // --- 节点管理 ---
    std::string AddNode(std::unique_ptr<IFlowNode> node, const QPointF& pos = QPointF(0.0, 0.0), const std::string& customId = "");
    bool RemoveNode(const std::string& nodeId);
    FlowGraphNode* FindNode(const std::string& nodeId);
    const FlowGraphNode* FindNode(const std::string& nodeId) const;
    const std::vector<std::unique_ptr<FlowGraphNode>>& GetNodes() const { return _nodes; }
    int GetNodeCount() const { return static_cast<int>(_nodes.size()); }

    void SetNodePosition(const std::string& nodeId, const QPointF& pos);
    void SetNodeEnabled(const std::string& nodeId, bool enabled);
    void SetNodeCustomLabel(const std::string& nodeId, const std::string& label);

    // --- 连线管理 ---
    bool CanConnect(
        const std::string& srcNodeId,
        const std::string& srcPort,
        const std::string& dstNodeId,
        const std::string& dstPort,
        std::string& outReason) const;

    std::string AddEdge(
        const std::string& srcNodeId,
        const std::string& srcPort,
        const std::string& dstNodeId,
        const std::string& dstPort,
        std::string& outError);

    bool RemoveEdge(const std::string& edgeId);
    const std::vector<FlowEdge>& GetEdges() const { return _edges; }

    /**
     * @brief 判断源端口数据类型是否可安全接入目标输入端口
     * @param srcType 上游输出端口数据类型
     * @param dstType 下游输入端口数据类型
     * @return 兼容可连接返回 true
     */
    static bool ArePortTypesCompatible(PortDataType srcType, PortDataType dstType);

    void Clear();
    void AutoLayout();

    /**
     * @brief 获取当前流程图排布方向
     * @return FlowOrientation 枚举值（水平或纵向）
     */
    FlowOrientation GetOrientation() const { return _orientation; }

    /**
     * @brief 设置流程图排布方向并按需自动重排节点位置
     * @param orientation 目标流向（Horizontal 水平 / Vertical 纵向）
     * @param relayout 是否触发一次拓扑自动排版
     */
    void SetOrientation(FlowOrientation orientation, bool relayout = true);

    // --- 调度与执行 ---
    void MarkDirtyFrom(const std::string& nodeId);
    void MarkAllDirty();

    bool TopologicalSort(std::vector<std::string>& outNodeOrder, std::string& outError) const;

    /**
     * @brief 执行整张流程图（用于界面实时交互与局部增量缓存）
     * @param sourceImage 当前输入图像
     * @param forceAll 是否强制全量重算
     * @return 无运行异常返回 true
     */
    bool Execute(const cv::Mat& sourceImage, bool forceAll = false);

    /**
     * @brief 在独立状态副本上无副作用执行整张流程图（供批量检测或质检验证调用）
     * @param sourceImage 输入待检图像
     * @param outSummary 执行汇总结果
     * @return 无运行异常返回 true
     */
    bool ExecuteIsolated(const cv::Mat& sourceImage, FlowExecutionSummary& outSummary) const;

    const FlowExecutionSummary& GetLastSummary() const { return _lastSummary; }
    cv::Mat GetNodePreviewImage(const std::string& nodeId) const;

    /**
     * @brief 从旧版线性/多分支 PipelineManager 转换生成 DAG 流程图
     * @param legacyPipeline 旧版流水线管理器
     */
    void ConvertFromLegacyPipeline(const PipelineManager& legacyPipeline);

    // --- 序列化 ---
    QJsonObject ToJson() const;
    bool FromJson(const QJsonObject& obj, std::string& outError);

signals:
    void GraphChanged();
    void NodeExecuted(const QString& nodeId, double timeMs);
    void ExecutionCompleted(double totalTimeMs);
    void ExecutionError(const QString& nodeId, const QString& errorMsg);

private:
    std::vector<std::unique_ptr<FlowGraphNode>> _nodes;
    std::vector<FlowEdge> _edges;
    int _nextNodeSeq = 1;
    int _nextEdgeSeq = 1;
    FlowOrientation _orientation = FlowOrientation::Horizontal;
    FlowExecutionSummary _lastSummary;

    std::string AllocateNodeId();
    std::string AllocateEdgeId();
    bool WouldCreateCycle(const std::string& srcNodeId, const std::string& dstNodeId) const;
};
