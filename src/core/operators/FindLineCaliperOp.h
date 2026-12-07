#pragma once

#include "../FlowNodeBase.h"

/**
 * @brief 仿 VisionPro CogFindLineTool 的多卡尺找线算子
 *
 * 沿待测区域均匀布置多个一维灰度卡尺窗口，在每个卡尺投影波形中定位亚像素灰度跃迁点，
 * 结合 RANSAC 共识与离群点数量/距离门限剔除异常点，对有效内点执行正交最小二乘直线拟合。
 * 支持卡尺角度旋转、正反边缘极性筛选、边缘选择策略、Measurement/RotatedRect ROI 及 FixturePose 跟随。
 */
class FindLineCaliperFlowNode : public FlowNodeBase
{
public:
    /**
     * @brief 构造函数，初始化卡尺、极性、离群点剔除与角度公差参数
     */
    FindLineCaliperFlowNode();
    ~FindLineCaliperFlowNode() override = default;

    std::string GetTypeName() const override
    {
        return "FindLineCaliper";
    }

    std::string GetDisplayName() const override
    {
        return "📐 找线卡尺 (FindLine Caliper)";
    }

    OpCategory GetCategory() const override
    {
        return OpCategory::HoughTransform;
    }

    std::string GetDescription() const override
    {
        return "仿 CogFindLineTool 多卡尺阵列：提取灰度跃迁亚像素边缘点并剔除离群点后最小二乘拟合直线，支持卡尺角度与离群点参数调节。";
    }

    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override
    {
        return true;
    }

    std::string GenerateCppCode(
        const std::map<std::string, std::string>& inputVars,
        const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(
        const std::map<std::string, std::string>& inputVars,
        const std::map<std::string, std::string>& outputVars) const override;

    std::unique_ptr<IFlowNode> Clone() const override
    {
        return std::make_unique<FindLineCaliperFlowNode>(*this);
    }
};
