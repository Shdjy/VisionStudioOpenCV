#include "FlowGraph.h"
#include "../core/FlowNodeRegistry.h"
#include "../core/PipelineContext.h"
#include "../utils/Logger.h"
#include <algorithm>
#include <chrono>
#include <exception>
#include <map>
#include <queue>
#include <set>

QJsonObject FlowEdge::ToJson() const
{
    QJsonObject obj;
    obj["id"] = QString::fromStdString(Id);
    obj["sourceNodeId"] = QString::fromStdString(SourceNodeId);
    obj["sourcePort"] = QString::fromStdString(SourcePort);
    obj["targetNodeId"] = QString::fromStdString(TargetNodeId);
    obj["targetPort"] = QString::fromStdString(TargetPort);
    return obj;
}

FlowEdge FlowEdge::FromJson(const QJsonObject& obj)
{
    FlowEdge edge;
    edge.Id = obj["id"].toString().toStdString();
    edge.SourceNodeId = obj["sourceNodeId"].toString().toStdString();
    edge.SourcePort = obj["sourcePort"].toString().toStdString();
    edge.TargetNodeId = obj["targetNodeId"].toString().toStdString();
    edge.TargetPort = obj["targetPort"].toString().toStdString();
    return edge;
}

FlowGraph::FlowGraph(QObject* parent)
    : QObject(parent)
{
}

std::string FlowGraph::AllocateNodeId()
{
    while (true)
    {
        std::string candidate = "node_" + std::to_string(_nextNodeSeq++);
        if (FindNode(candidate) == nullptr)
        {
            return candidate;
        }
    }
}

std::string FlowGraph::AllocateEdgeId()
{
    while (true)
    {
        std::string candidate = "edge_" + std::to_string(_nextEdgeSeq++);
        bool exists = std::any_of(_edges.begin(), _edges.end(), [&](const FlowEdge& e) {
            return e.Id == candidate;
        });
        if (!exists)
        {
            return candidate;
        }
    }
}

std::string FlowGraph::AddNode(std::unique_ptr<IFlowNode> node, const QPointF& pos, const std::string& customId)
{
    if (!node)
    {
        return "";
    }

    auto graphNode = std::make_unique<FlowGraphNode>();
    graphNode->Id = (!customId.empty() && FindNode(customId) == nullptr) ? customId : AllocateNodeId();
    graphNode->Node = std::move(node);
    graphNode->Position = pos;
    graphNode->IsDirty = true;

    std::string assignedId = graphNode->Id;
    _nodes.push_back(std::move(graphNode));

    emit GraphChanged();
    return assignedId;
}

bool FlowGraph::RemoveNode(const std::string& nodeId)
{
    auto it = std::find_if(_nodes.begin(), _nodes.end(), [&](const std::unique_ptr<FlowGraphNode>& n) {
        return n && n->Id == nodeId;
    });
    if (it == _nodes.end())
    {
        return false;
    }

    std::vector<std::string> downstream;
    for (const auto& edge : _edges)
    {
        if (edge.SourceNodeId == nodeId)
        {
            downstream.push_back(edge.TargetNodeId);
        }
    }

    _edges.erase(
        std::remove_if(_edges.begin(), _edges.end(), [&](const FlowEdge& e) {
            return e.SourceNodeId == nodeId || e.TargetNodeId == nodeId;
        }),
        _edges.end());

    _nodes.erase(it);

    for (const auto& dId : downstream)
    {
        MarkDirtyFrom(dId);
    }
    emit GraphChanged();
    return true;
}

FlowGraphNode* FlowGraph::FindNode(const std::string& nodeId)
{
    for (auto& n : _nodes)
    {
        if (n && n->Id == nodeId)
        {
            return n.get();
        }
    }
    return nullptr;
}

const FlowGraphNode* FlowGraph::FindNode(const std::string& nodeId) const
{
    for (const auto& n : _nodes)
    {
        if (n && n->Id == nodeId)
        {
            return n.get();
        }
    }
    return nullptr;
}

void FlowGraph::SetNodePosition(const std::string& nodeId, const QPointF& pos)
{
    if (FlowGraphNode* node = FindNode(nodeId))
    {
        node->Position = pos;
    }
}

void FlowGraph::SetNodeEnabled(const std::string& nodeId, bool enabled)
{
    if (FlowGraphNode* node = FindNode(nodeId))
    {
        if (node->Enabled != enabled)
        {
            node->Enabled = enabled;
            MarkDirtyFrom(nodeId);
            emit GraphChanged();
        }
    }
}

void FlowGraph::SetNodeCustomLabel(const std::string& nodeId, const std::string& label)
{
    if (FlowGraphNode* node = FindNode(nodeId))
    {
        node->CustomLabel = label;
        emit GraphChanged();
    }
}

bool FlowGraph::ArePortTypesCompatible(PortDataType srcType, PortDataType dstType)
{
    if (srcType == dstType)
    {
        return true;
    }
    // 允许 Bool 与 Numeric 在需要时做显式兼容（0/1）
    if (srcType == PortDataType::Bool && dstType == PortDataType::Numeric)
    {
        return true;
    }
    return false;
}

bool FlowGraph::WouldCreateCycle(const std::string& srcNodeId, const std::string& dstNodeId) const
{
    if (srcNodeId == dstNodeId)
    {
        return true;
    }

    // 检查从 dstNodeId 出发沿已有边是否能到达 srcNodeId
    std::set<std::string> visited;
    std::queue<std::string> q;
    q.push(dstNodeId);
    visited.insert(dstNodeId);

    while (!q.empty())
    {
        std::string cur = q.front();
        q.pop();
        if (cur == srcNodeId)
        {
            return true;
        }
        for (const auto& edge : _edges)
        {
            if (edge.SourceNodeId == cur && visited.find(edge.TargetNodeId) == visited.end())
            {
                visited.insert(edge.TargetNodeId);
                q.push(edge.TargetNodeId);
            }
        }
    }
    return false;
}

bool FlowGraph::CanConnect(
    const std::string& srcNodeId,
    const std::string& srcPort,
    const std::string& dstNodeId,
    const std::string& dstPort,
    std::string& outReason) const
{
    const FlowGraphNode* srcNode = FindNode(srcNodeId);
    const FlowGraphNode* dstNode = FindNode(dstNodeId);
    if (!srcNode || !srcNode->Node || !dstNode || !dstNode->Node)
    {
        outReason = "源节点或目标节点不存在";
        return false;
    }

    if (srcNodeId == dstNodeId)
    {
        outReason = "禁止节点自连";
        return false;
    }

    const auto outPorts = srcNode->Node->GetOutputPorts();
    auto srcIt = std::find_if(outPorts.begin(), outPorts.end(), [&](const PortDescriptor& p) {
        return p.Name == srcPort;
    });
    if (srcIt == outPorts.end())
    {
        outReason = "源端口不存在: " + srcPort;
        return false;
    }

    const auto inPorts = dstNode->Node->GetInputPorts();
    auto dstIt = std::find_if(inPorts.begin(), inPorts.end(), [&](const PortDescriptor& p) {
        return p.Name == dstPort;
    });
    if (dstIt == inPorts.end())
    {
        outReason = "目标端口不存在: " + dstPort;
        return false;
    }

    if (!ArePortTypesCompatible(srcIt->Type, dstIt->Type))
    {
        outReason = "端口数据类型不匹配: " + PortDataTypeToString(srcIt->Type) +
                    " 无法连接到 " + PortDataTypeToString(dstIt->Type);
        return false;
    }

    for (const auto& e : _edges)
    {
        if (e.SourceNodeId == srcNodeId && e.SourcePort == srcPort &&
            e.TargetNodeId == dstNodeId && e.TargetPort == dstPort)
        {
            outReason = "连线已存在";
            return false;
        }
    }

    if (WouldCreateCycle(srcNodeId, dstNodeId))
    {
        outReason = "该连线会导致流程图形成闭环";
        return false;
    }

    return true;
}

std::string FlowGraph::AddEdge(
    const std::string& srcNodeId,
    const std::string& srcPort,
    const std::string& dstNodeId,
    const std::string& dstPort,
    std::string& outError)
{
    if (!CanConnect(srcNodeId, srcPort, dstNodeId, dstPort, outError))
    {
        return "";
    }

    // 对于非聚合端口（非 Detections/Measurements），若目标端口已有旧连线则先替换，符合交互直觉
    const FlowGraphNode* dstNode = FindNode(dstNodeId);
    PortDataType targetType = PortDataType::Image;
    for (const auto& p : dstNode->Node->GetInputPorts())
    {
        if (p.Name == dstPort)
        {
            targetType = p.Type;
            break;
        }
    }
    if (targetType != PortDataType::Detections && targetType != PortDataType::Measurements)
    {
        _edges.erase(
            std::remove_if(_edges.begin(), _edges.end(), [&](const FlowEdge& e) {
                return e.TargetNodeId == dstNodeId && e.TargetPort == dstPort;
            }),
            _edges.end());
    }

    FlowEdge edge;
    edge.Id = AllocateEdgeId();
    edge.SourceNodeId = srcNodeId;
    edge.SourcePort = srcPort;
    edge.TargetNodeId = dstNodeId;
    edge.TargetPort = dstPort;
    _edges.push_back(edge);

    MarkDirtyFrom(dstNodeId);
    emit GraphChanged();
    return edge.Id;
}

bool FlowGraph::RemoveEdge(const std::string& edgeId)
{
    auto it = std::find_if(_edges.begin(), _edges.end(), [&](const FlowEdge& e) {
        return e.Id == edgeId;
    });
    if (it == _edges.end())
    {
        return false;
    }

    std::string targetId = it->TargetNodeId;
    _edges.erase(it);
    MarkDirtyFrom(targetId);
    emit GraphChanged();
    return true;
}

void FlowGraph::Clear()
{
    _nodes.clear();
    _edges.clear();
    _nextNodeSeq = 1;
    _nextEdgeSeq = 1;
    _lastSummary = FlowExecutionSummary{};
    emit GraphChanged();
}

void FlowGraph::MarkDirtyFrom(const std::string& nodeId)
{
    std::set<std::string> visited;
    std::queue<std::string> q;
    q.push(nodeId);
    visited.insert(nodeId);

    while (!q.empty())
    {
        std::string cur = q.front();
        q.pop();
        if (FlowGraphNode* n = FindNode(cur))
        {
            n->IsDirty = true;
        }
        for (const auto& edge : _edges)
        {
            if (edge.SourceNodeId == cur && visited.find(edge.TargetNodeId) == visited.end())
            {
                visited.insert(edge.TargetNodeId);
                q.push(edge.TargetNodeId);
            }
        }
    }
}

void FlowGraph::MarkAllDirty()
{
    for (auto& n : _nodes)
    {
        if (n)
        {
            n->IsDirty = true;
        }
    }
}

bool FlowGraph::TopologicalSort(std::vector<std::string>& outNodeOrder, std::string& outError) const
{
    outNodeOrder.clear();
    std::map<std::string, int> inDegree;
    std::map<std::string, std::vector<std::string>> adj;

    for (const auto& n : _nodes)
    {
        if (n)
        {
            inDegree[n->Id] = 0;
        }
    }

    for (const auto& e : _edges)
    {
        if (inDegree.find(e.SourceNodeId) == inDegree.end() ||
            inDegree.find(e.TargetNodeId) == inDegree.end())
        {
            continue;
        }
        adj[e.SourceNodeId].push_back(e.TargetNodeId);
        inDegree[e.TargetNodeId]++;
    }

    std::queue<std::string> q;
    for (const auto& n : _nodes)
    {
        if (n && inDegree[n->Id] == 0)
        {
            q.push(n->Id);
        }
    }

    while (!q.empty())
    {
        std::string cur = q.front();
        q.pop();
        outNodeOrder.push_back(cur);

        for (const auto& next : adj[cur])
        {
            inDegree[next]--;
            if (inDegree[next] == 0)
            {
                q.push(next);
            }
        }
    }

    if (outNodeOrder.size() != _nodes.size())
    {
        outError = "检测到流程图存在环路，无法拓扑调度";
        return false;
    }
    return true;
}

void FlowGraph::SetOrientation(FlowOrientation orientation, bool relayout)
{
    if (_orientation == orientation && !relayout)
    {
        return;
    }

    _orientation = orientation;
    if (relayout && !_nodes.empty())
    {
        AutoLayout();
        return;
    }

    emit GraphChanged();
}

void FlowGraph::AutoLayout()
{
    std::vector<std::string> order;
    std::string err;
    if (!TopologicalSort(order, err))
    {
        return;
    }

    std::map<std::string, int> depth;
    for (const auto& id : order)
    {
        int maxParentDepth = -1;
        for (const auto& e : _edges)
        {
            if (e.TargetNodeId == id)
            {
                maxParentDepth = std::max(maxParentDepth, depth[e.SourceNodeId]);
            }
        }
        depth[id] = maxParentDepth + 1;
    }

    std::map<int, int> laneCounter;
    if (_orientation == FlowOrientation::Vertical)
    {
        const double xSpacing = 310.0;
        const double ySpacing = 148.0;
        for (const auto& id : order)
        {
            int d = depth[id];
            int lane = laneCounter[d]++;
            if (FlowGraphNode* n = FindNode(id))
            {
                n->Position = QPointF(60.0 + lane * xSpacing, 40.0 + d * ySpacing);
            }
        }
    }
    else
    {
        const double xSpacing = 270.0;
        const double ySpacing = 150.0;
        for (const auto& id : order)
        {
            int d = depth[id];
            int lane = laneCounter[d]++;
            if (FlowGraphNode* n = FindNode(id))
            {
                n->Position = QPointF(60.0 + d * xSpacing, 60.0 + lane * ySpacing);
            }
        }
    }
    emit GraphChanged();
}

bool FlowGraph::Execute(const cv::Mat& sourceImage, bool forceAll)
{
    if (sourceImage.empty() && _nodes.empty())
    {
        return false;
    }

    if (!sourceImage.empty())
    {
        PipelineContext::Instance().SetSourceImage(sourceImage);
    }

    if (forceAll)
    {
        MarkAllDirty();
    }

    std::vector<std::string> order;
    std::string sortErr;
    if (!TopologicalSort(order, sortErr))
    {
        _lastSummary = FlowExecutionSummary{};
        _lastSummary.Success = false;
        _lastSummary.ErrorMessage = sortErr;
        emit ExecutionError("", QString::fromStdString(sortErr));
        return false;
    }

    auto totalStart = std::chrono::high_resolution_clock::now();
    FlowExecutionSummary summary;
    summary.Success = true;
    cv::Mat activeSource = sourceImage;
    summary.EffectiveSourceImage = activeSource;

    std::map<std::string, bool> nodeActive;
    for (const auto& id : order)
    {
        nodeActive[id] = true;
    }

    bool anyExplicitFail = false;
    bool hasAnyVerdictNode = false;
    bool hasFinalVerdictNode = false;
    NodeVerdictStatus finalNodeVerdict = NodeVerdictStatus::Neutral;
    std::string finalNodeReason;
    cv::Mat lastActiveImg = sourceImage;

    for (const auto& nodeId : order)
    {
        FlowGraphNode* gNode = FindNode(nodeId);
        if (!gNode || !gNode->Node)
        {
            continue;
        }

        // 检查入边是否全来自未激活分支或已失败节点
        std::vector<FlowEdge> incomingEdges;
        for (const auto& e : _edges)
        {
            if (e.TargetNodeId == nodeId)
            {
                incomingEdges.push_back(e);
            }
        }

        bool hasIncomingControl = !incomingEdges.empty();
        bool anyActiveIncoming = !hasIncomingControl;
        for (const auto& e : incomingEdges)
        {
            const FlowGraphNode* srcNode = FindNode(e.SourceNodeId);
            if (srcNode && nodeActive[e.SourceNodeId] && srcNode->LastError.empty())
            {
                if (srcNode->LastOutput.IsBranchActive(e.SourcePort))
                {
                    anyActiveIncoming = true;
                    break;
                }
            }
        }

        if (!gNode->Enabled || !anyActiveIncoming)
        {
            nodeActive[nodeId] = false;
            gNode->LastExecuted = false;
            gNode->LastTimeMs = 0.0;
            gNode->LastError.clear();
            gNode->LastOutput = FlowNodeOutput{};
            gNode->LastOutput.Verdict = NodeVerdictStatus::Skipped;

            // 禁用节点时尽量把主图像输入透传下去，保持传统旁路习惯
            if (!gNode->Enabled && anyActiveIncoming)
            {
                nodeActive[nodeId] = true;
                for (const auto& e : incomingEdges)
                {
                    const FlowGraphNode* srcNode = FindNode(e.SourceNodeId);
                    if (srcNode)
                    {
                        auto it = srcNode->LastOutput.Ports.find(e.SourcePort);
                        if (it != srcNode->LastOutput.Ports.end() && it->second.Type == PortDataType::Image)
                        {
                            gNode->LastOutput.SetPort("out", it->second);
                            gNode->LastOutput.PreviewImage = it->second.GetImage();
                            break;
                        }
                    }
                }
            }

            summary.SkippedCount++;
            FlowNodeMetric metric;
            metric.NodeId = nodeId;
            metric.TypeName = gNode->Node->GetTypeName();
            metric.DisplayName = gNode->Node->GetDisplayName();
            metric.Verdict = NodeVerdictStatus::Skipped;
            summary.NodeMetrics.push_back(metric);
            continue;
        }

        // 构造节点输入包
        FlowNodeInput nodeInput;
        nodeInput.SourceImage = activeSource;
        for (const auto& e : incomingEdges)
        {
            const FlowGraphNode* srcNode = FindNode(e.SourceNodeId);
            if (!srcNode || !nodeActive[e.SourceNodeId] || !srcNode->LastOutput.IsBranchActive(e.SourcePort))
            {
                continue;
            }
            auto portIt = srcNode->LastOutput.Ports.find(e.SourcePort);
            if (portIt != srcNode->LastOutput.Ports.end())
            {
                nodeInput.UpstreamPackets.push_back(portIt->second);
                if (nodeInput.Ports.find(e.TargetPort) == nodeInput.Ports.end())
                {
                    nodeInput.Ports[e.TargetPort] = portIt->second;
                }
            }
        }

        // 检查是否命中缓存
        if (gNode->IsDirty || forceAll)
        {
            FlowNodeOutput out;
            std::string errMsg;
            bool ok = false;
            auto t0 = std::chrono::high_resolution_clock::now();
            try
            {
                ok = gNode->Node->Execute(nodeInput, out, errMsg);
            }
            catch (const cv::Exception& ex)
            {
                errMsg = ex.what();
                ok = false;
            }
            catch (const std::exception& ex)
            {
                errMsg = ex.what();
                ok = false;
            }
            catch (...)
            {
                errMsg = "节点抛出了未知异常";
                ok = false;
            }
            auto t1 = std::chrono::high_resolution_clock::now();
            gNode->LastTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
            gNode->LastExecuted = true;

            if (ok)
            {
                gNode->LastOutput = std::move(out);
                gNode->LastError.clear();
                gNode->IsDirty = false;
                emit NodeExecuted(QString::fromStdString(nodeId), gNode->LastTimeMs);
            }
            else
            {
                gNode->LastError = errMsg.empty() ? "执行失败" : errMsg;
                gNode->LastOutput = std::move(out);
                gNode->LastOutput.Verdict = NodeVerdictStatus::Error;
                gNode->IsDirty = true;
                summary.Success = false;
                if (summary.FailedNodeId.empty())
                {
                    summary.FailedNodeId = nodeId;
                    summary.ErrorMessage = gNode->LastError;
                }
                Logger::Warn("FlowGraph", "节点 [" + gNode->Node->GetTypeName() + "] 执行失败: " + gNode->LastError);
                emit ExecutionError(QString::fromStdString(nodeId), QString::fromStdString(gNode->LastError));
            }
        }

        summary.ExecutedCount++;
        const auto& out = gNode->LastOutput;
        if (gNode->Node->GetTypeName() == "ImageSource")
        {
            auto outPortIt = out.Ports.find("out");
            if (outPortIt != out.Ports.end() && outPortIt->second.Type == PortDataType::Image)
            {
                cv::Mat srcOut = outPortIt->second.GetImage();
                if (!srcOut.empty())
                {
                    activeSource = srcOut;
                    summary.EffectiveSourceImage = srcOut;
                    PipelineContext::Instance().SetSourceImage(srcOut);
                }
            }
        }
        if (!out.PreviewImage.empty())
        {
            lastActiveImg = out.PreviewImage;
        }

        // 汇集目标、缺陷与测量结果（FinalVerdict 为汇总终审节点，避免二次叠加重复计数）
        if (gNode->Node->GetTypeName() != "FinalVerdict")
        {
            summary.AggregatedPayload.Objects.insert(
                summary.AggregatedPayload.Objects.end(),
                out.InspectionPayload.Objects.begin(),
                out.InspectionPayload.Objects.end());
            summary.AggregatedPayload.Defects.insert(
                summary.AggregatedPayload.Defects.end(),
                out.InspectionPayload.Defects.begin(),
                out.InspectionPayload.Defects.end());
            for (auto it = out.InspectionPayload.Measurements.begin(); it != out.InspectionPayload.Measurements.end(); ++it)
            {
                summary.AggregatedPayload.Measurements[it.key()] = it.value();
            }
        }

        if (gNode->Node->GetTypeName() == "FinalVerdict")
        {
            hasFinalVerdictNode = true;
            finalNodeVerdict = out.Verdict;
            finalNodeReason = out.VerdictReason;
            summary.FinalPreviewImage = out.PreviewImage;
        }
        else if (out.Verdict == NodeVerdictStatus::Pass || out.Verdict == NodeVerdictStatus::Fail)
        {
            hasAnyVerdictNode = true;
            if (out.Verdict == NodeVerdictStatus::Fail)
            {
                anyExplicitFail = true;
            }
            if (!out.VerdictReason.empty())
            {
                summary.VerdictReasons.push_back("[" + gNode->Node->GetDisplayName() + "] " + out.VerdictReason);
            }
        }

        FlowNodeMetric metric;
        metric.NodeId = nodeId;
        metric.TypeName = gNode->Node->GetTypeName();
        metric.DisplayName = gNode->Node->GetDisplayName();
        metric.DurationMs = gNode->LastTimeMs;
        metric.Verdict = out.Verdict;
        metric.VerdictReason = out.VerdictReason;
        metric.ErrorMessage = gNode->LastError;
        summary.NodeMetrics.push_back(metric);
    }

    auto totalEnd = std::chrono::high_resolution_clock::now();
    summary.TotalDurationMs = std::chrono::duration<double, std::milli>(totalEnd - totalStart).count();

    if (!summary.Success)
    {
        summary.GlobalVerdict = NodeVerdictStatus::Error;
        summary.VerdictReasons.insert(summary.VerdictReasons.begin(), "流程执行异常: " + summary.ErrorMessage);
    }
    else if (hasFinalVerdictNode)
    {
        summary.GlobalVerdict = finalNodeVerdict;
        if (!finalNodeReason.empty())
        {
            summary.VerdictReasons.insert(summary.VerdictReasons.begin(), finalNodeReason);
        }
    }
    else if (hasAnyVerdictNode)
    {
        summary.GlobalVerdict = anyExplicitFail ? NodeVerdictStatus::Fail : NodeVerdictStatus::Pass;
    }
    else
    {
        summary.GlobalVerdict = NodeVerdictStatus::Neutral;
    }

    if (summary.FinalPreviewImage.empty())
    {
        summary.FinalPreviewImage = lastActiveImg;
    }

    _lastSummary = summary;
    emit ExecutionCompleted(summary.TotalDurationMs);
    return summary.Success;
}

bool FlowGraph::ExecuteIsolated(const cv::Mat& sourceImage, FlowExecutionSummary& outSummary) const
{
    FlowGraph cloneGraph;
    std::string err;
    QJsonObject json = ToJson();
    if (!cloneGraph.FromJson(json, err))
    {
        outSummary = FlowExecutionSummary{};
        outSummary.Success = false;
        outSummary.GlobalVerdict = NodeVerdictStatus::Error;
        outSummary.ErrorMessage = err;
        return false;
    }

    // 额外同步未序列化的运行时示教数据（深拷贝节点最稳妥）
    for (size_t i = 0; i < _nodes.size() && i < cloneGraph._nodes.size(); ++i)
    {
        if (_nodes[i] && _nodes[i]->Node && cloneGraph._nodes[i])
        {
            cloneGraph._nodes[i]->Node = _nodes[i]->Node->Clone();
        }
    }

    bool ok = cloneGraph.Execute(sourceImage, true);
    outSummary = cloneGraph.GetLastSummary();
    return ok;
}

cv::Mat FlowGraph::GetNodePreviewImage(const std::string& nodeId) const
{
    if (const FlowGraphNode* n = FindNode(nodeId))
    {
        return n->LastOutput.PreviewImage;
    }
    return cv::Mat();
}

void FlowGraph::ConvertFromLegacyPipeline(const PipelineManager& legacyPipeline)
{
    Clear();

    std::string srcId = AddNode(FlowNodeRegistry::Instance().Create("ImageSource"), QPointF(60.0, 120.0));
    int branchCount = legacyPipeline.GetBranchCount();

    for (int b = 0; b < branchCount; ++b)
    {
        int stepCount = legacyPipeline.GetBranchStepCount(b);
        std::string prevId = srcId;
        std::string prevPort = "out";
        double yBase = 120.0 + b * 170.0;

        for (int s = 0; s < stepCount; ++s)
        {
            const PipelineStep* step = legacyPipeline.GetBranchStep(b, s);
            if (!step || !step->GetOpNode())
            {
                continue;
            }
            auto node = FlowNodeRegistry::Instance().Create(step->GetOpNode()->GetName());
            if (!node)
            {
                continue;
            }

            // 拷贝旧算子全部参数值
            for (const auto& p : step->GetOpNode()->GetParameters())
            {
                node->SetParameter(p.Name, p.Value);
            }

            std::string curId = AddNode(std::move(node), QPointF(60.0 + (s + 1) * 260.0, yBase));
            SetNodeEnabled(curId, step->IsEnabled());

            std::string edgeErr;
            AddEdge(prevId, prevPort, curId, "in", edgeErr);
            prevId = curId;
            prevPort = "out";
        }
    }
    emit GraphChanged();
}

QJsonObject FlowGraph::ToJson() const
{
    QJsonObject obj;
    obj["nextNodeSeq"] = _nextNodeSeq;
    obj["nextEdgeSeq"] = _nextEdgeSeq;
    obj["orientation"] = (_orientation == FlowOrientation::Vertical) ? "vertical" : "horizontal";

    QJsonArray nodesArr;
    for (const auto& gn : _nodes)
    {
        if (!gn || !gn->Node)
        {
            continue;
        }
        QJsonObject nObj;
        nObj["id"] = QString::fromStdString(gn->Id);
        nObj["typeName"] = QString::fromStdString(gn->Node->GetTypeName());
        nObj["customLabel"] = QString::fromStdString(gn->CustomLabel);
        nObj["x"] = gn->Position.x();
        nObj["y"] = gn->Position.y();
        nObj["enabled"] = gn->Enabled;

        QJsonObject paramsObj;
        for (const auto& p : gn->Node->GetParameters())
        {
            QString key = QString::fromStdString(p.Name);
            if (std::holds_alternative<int>(p.Value))
            {
                paramsObj[key] = std::get<int>(p.Value);
            }
            else if (std::holds_alternative<double>(p.Value))
            {
                paramsObj[key] = std::get<double>(p.Value);
            }
            else if (std::holds_alternative<bool>(p.Value))
            {
                paramsObj[key] = std::get<bool>(p.Value);
            }
            else if (std::holds_alternative<std::string>(p.Value))
            {
                paramsObj[key] = QString::fromStdString(std::get<std::string>(p.Value));
            }
        }
        nObj["parameters"] = paramsObj;

        QJsonObject extraObj;
        gn->Node->SaveExtraState(extraObj);
        if (!extraObj.isEmpty())
        {
            nObj["extraState"] = extraObj;
        }
        nodesArr.append(nObj);
    }
    obj["nodes"] = nodesArr;

    QJsonArray edgesArr;
    for (const auto& edge : _edges)
    {
        edgesArr.append(edge.ToJson());
    }
    obj["edges"] = edgesArr;
    return obj;
}

bool FlowGraph::FromJson(const QJsonObject& obj, std::string& outError)
{
    FlowGraph staged;
    staged._nextNodeSeq = std::max(1, obj["nextNodeSeq"].toInt(1));
    staged._nextEdgeSeq = std::max(1, obj["nextEdgeSeq"].toInt(1));
    staged._orientation = (obj["orientation"].toString("horizontal") == "vertical")
                              ? FlowOrientation::Vertical
                              : FlowOrientation::Horizontal;

    QJsonArray nodesArr = obj["nodes"].toArray();
    for (const auto& item : nodesArr)
    {
        QJsonObject nObj = item.toObject();
        std::string id = nObj["id"].toString().toStdString();
        std::string typeName = nObj["typeName"].toString().toStdString();

        auto flowNode = FlowNodeRegistry::Instance().Create(typeName);
        if (!flowNode)
        {
            outError = "未注册的流程图节点类型: " + typeName;
            return false;
        }

        QJsonObject paramsObj = nObj["parameters"].toObject();
        for (auto it = paramsObj.begin(); it != paramsObj.end(); ++it)
        {
            std::string pName = it.key().toStdString();
            OpParameter* paramMeta = flowNode->FindParameter(pName);
            if (!paramMeta)
            {
                continue;
            }
            if (paramMeta->Type == ParamType::IntSlider || paramMeta->Type == ParamType::ComboBox)
            {
                flowNode->SetParameter(pName, it.value().toInt());
            }
            else if (paramMeta->Type == ParamType::DoubleSlider)
            {
                flowNode->SetParameter(pName, it.value().toDouble());
            }
            else if (paramMeta->Type == ParamType::CheckBox)
            {
                flowNode->SetParameter(pName, it.value().toBool());
            }
            else if (paramMeta->Type == ParamType::FilePath)
            {
                flowNode->SetParameter(pName, it.value().toString().toStdString());
            }
        }

        if (nObj.contains("extraState"))
        {
            flowNode->LoadExtraState(nObj["extraState"].toObject());
        }

        std::string addedId = staged.AddNode(
            std::move(flowNode),
            QPointF(nObj["x"].toDouble(0.0), nObj["y"].toDouble(0.0)),
            id);
        staged.SetNodeEnabled(addedId, nObj["enabled"].toBool(true));
        staged.SetNodeCustomLabel(addedId, nObj["customLabel"].toString().toStdString());
    }

    QJsonArray edgesArr = obj["edges"].toArray();
    for (const auto& item : edgesArr)
    {
        FlowEdge edge = FlowEdge::FromJson(item.toObject());
        std::string edgeErr;
        if (staged.AddEdge(edge.SourceNodeId, edge.SourcePort, edge.TargetNodeId, edge.TargetPort, edgeErr).empty())
        {
            outError = "加载连线失败: " + edgeErr;
            return false;
        }
    }

    // 事务提交
    _nodes = std::move(staged._nodes);
    _edges = std::move(staged._edges);
    _nextNodeSeq = staged._nextNodeSeq;
    _nextEdgeSeq = staged._nextEdgeSeq;
    _orientation = staged._orientation;
    _lastSummary = FlowExecutionSummary{};
    emit GraphChanged();
    return true;
}
