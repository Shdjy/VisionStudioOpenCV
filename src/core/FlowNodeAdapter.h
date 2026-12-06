#pragma once

#include "IFlowNode.h"
#include "IOpNode.h"
#include <memory>

/**
 * @brief 旧版 IOpNode 算子到新 DAG IFlowNode 的适配器类 (Adapter Pattern)
 *
 * 保证现有 60+ 个标准 OpenCV 算子无需重写即可直接接入 DAG 流程图并支持双图/ROI 拼接。
 */
class LegacyOpFlowNodeAdapter : public IFlowNode
{
public:
    /**
     * @brief 构造适配器
     * @param opNode 被包装的旧版算子实例
     */
    explicit LegacyOpFlowNodeAdapter(std::unique_ptr<IOpNode> opNode);
    ~LegacyOpFlowNodeAdapter() override = default;

    std::string GetTypeName() const override;
    std::string GetDisplayName() const override;
    OpCategory GetCategory() const override;
    std::string GetDescription() const override;
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;

    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    std::vector<OpParameter>& GetParameters() override;
    const std::vector<OpParameter>& GetParameters() const override;
    bool SetParameter(const std::string& name, const std::variant<int, double, bool, std::string>& value) override;
    OpParameter* FindParameter(const std::string& name) override;

    const std::vector<OpResultItem>& GetLastResults() const override;

    std::string GenerateCppCode(
        const std::map<std::string, std::string>& inputVars,
        const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(
        const std::map<std::string, std::string>& inputVars,
        const std::map<std::string, std::string>& outputVars) const override;

    IOpNode* GetLegacyOpNode() override { return _opNode.get(); }
    const IOpNode* GetLegacyOpNode() const override { return _opNode.get(); }

    std::unique_ptr<IFlowNode> Clone() const override;

private:
    std::unique_ptr<IOpNode> _opNode;
    std::vector<OpParameter> _emptyParams;
    std::vector<OpResultItem> _emptyResults;
};
