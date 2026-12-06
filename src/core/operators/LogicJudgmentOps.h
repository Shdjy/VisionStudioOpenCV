#pragma once

#include "../FlowNodeBase.h"

/**
 * @brief 数值阈值与指标区间判定算子 (Threshold Compare)
 *
 * 对标 VisionMaster 分支/数值判定工具，订阅上游 Numeric 或 Measurements JSON 键值进行公差判别。
 */
class ThresholdCompareFlowNode : public FlowNodeBase
{
public:
    ThresholdCompareFlowNode();
    ~ThresholdCompareFlowNode() override = default;

    std::string GetTypeName() const override { return "ThresholdCompare"; }
    std::string GetDisplayName() const override { return "⚖️ 数值阈值比较判定 (Threshold Compare)"; }
    OpCategory GetCategory() const override { return OpCategory::LogicAndJudgment; }
    std::string GetDescription() const override { return "订阅上游数值或测量指标字典键值，按区间或比较符输出 OK/NG 布尔判定结果。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<ThresholdCompareFlowNode>(*this); }
};

/**
 * @brief 多路逻辑门汇总算子 (Logic Gate: AND / OR / NOT / XOR)
 */
class LogicGateFlowNode : public FlowNodeBase
{
public:
    LogicGateFlowNode();
    ~LogicGateFlowNode() override = default;

    std::string GetTypeName() const override { return "LogicGate"; }
    std::string GetDisplayName() const override { return "🔗 逻辑门汇总 (Logic Gate AND/OR)"; }
    OpCategory GetCategory() const override { return OpCategory::LogicAndJudgment; }
    std::string GetDescription() const override { return "汇总多路检测或判定节点的布尔信号，支持 AND/OR/NOT/XOR 组合逻辑输出。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<LogicGateFlowNode>(*this); }
};

/**
 * @brief 条件分支路由算子 (Condition Branch If / Else)
 *
 * 对标 VisionMaster 分支模块，根据上游布尔判定动态激活 True 或 False 下游分支，未激活分支将被调度器跳过。
 */
class ConditionBranchFlowNode : public FlowNodeBase
{
public:
    ConditionBranchFlowNode();
    ~ConditionBranchFlowNode() override = default;

    std::string GetTypeName() const override { return "ConditionBranch"; }
    std::string GetDisplayName() const override { return "🔀 条件分支路由 (If / Else Branch)"; }
    OpCategory GetCategory() const override { return OpCategory::LogicAndJudgment; }
    std::string GetDescription() const override { return "根据条件信号激活 True 或 False 分支控制流，未命中分支的下游节点自动跳过以节省算力。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<ConditionBranchFlowNode>(*this); }
};

/**
 * @brief 全局终审输出节点 (Final Verdict OK/NG)
 *
 * 汇总多路判定结果、缺陷/目标检测载体与图像，在画布上叠加 PASS/FAIL 徽标并产出最终质检报告。
 */
class FinalVerdictFlowNode : public FlowNodeBase
{
public:
    FinalVerdictFlowNode();
    ~FinalVerdictFlowNode() override = default;

    std::string GetTypeName() const override { return "FinalVerdict"; }
    std::string GetDisplayName() const override { return "🏁 全局终审输出 (Final OK/NG Verdict)"; }
    OpCategory GetCategory() const override { return OpCategory::LogicAndJudgment; }
    std::string GetDescription() const override { return "流程终点终审节点，汇集多路判定信号与检测集，生成最终 PASS/FAIL 决策与视觉徽标。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<FinalVerdictFlowNode>(*this); }
};
