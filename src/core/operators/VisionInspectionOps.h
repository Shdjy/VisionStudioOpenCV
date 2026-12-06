#pragma once

#include "../FlowNodeBase.h"

/**
 * @brief Blob 识别与目标计数算子 (支持识别 ROI、屏蔽 ROI 与位置修正绑定)
 */
class BlobInspectionFlowNode : public FlowNodeBase
{
public:
    BlobInspectionFlowNode();
    ~BlobInspectionFlowNode() override = default;

    std::string GetTypeName() const override { return "BlobInspection"; }
    std::string GetDisplayName() const override { return "🔎 Blob识别与计数 (Blob Inspection)"; }
    OpCategory GetCategory() const override { return OpCategory::ContourAnalysis; }
    std::string GetDescription() const override { return "在识别 ROI 内提取连通域目标（自动跟随定位基准并扣除屏蔽区），支持面积/圆度筛选与数量 NG 判定。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override { return true; }

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<BlobInspectionFlowNode>(*this); }
};

/**
 * @brief 表面缺陷检测算子 (支持识别 ROI、屏蔽 ROI、位置修正与示教差分)
 */
class SurfaceDefectFlowNode : public FlowNodeBase
{
public:
    SurfaceDefectFlowNode();
    ~SurfaceDefectFlowNode() override = default;

    std::string GetTypeName() const override { return "SurfaceDefectInspection"; }
    std::string GetDisplayName() const override { return "🛡️ 表面缺陷检测 (Surface Defect)"; }
    OpCategory GetCategory() const override { return OpCategory::ContourAnalysis; }
    std::string GetDescription() const override { return "支持局部对比度残差与示教基准差分两种缺陷识别方式，严格限定在位置修正后的识别 ROI 内检测。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override { return true; }
    bool SupportsTeach() const override { return true; }
    bool TeachFromImage(const cv::Mat& refImage, std::string& errorMsg) override;
    bool HasTeachData() const override { return !_refImage.empty(); }

    void SaveExtraState(QJsonObject& obj) const override;
    void LoadExtraState(const QJsonObject& obj) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override;

private:
    cv::Mat _refImage;
};

/**
 * @brief 卡尺边缘间距测量算子 (支持测量 ROI 与位置修正绑定)
 */
class CaliperMeasureFlowNode : public FlowNodeBase
{
public:
    CaliperMeasureFlowNode();
    ~CaliperMeasureFlowNode() override = default;

    std::string GetTypeName() const override { return "CaliperMeasure"; }
    std::string GetDisplayName() const override { return "📏 卡尺间距测量 (Caliper Measure)"; }
    OpCategory GetCategory() const override { return OpCategory::HoughTransform; }
    std::string GetDescription() const override { return "沿测量 ROI 投影梯度提取起止边缘对并计算间距，支持公差范围 NG 判定。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override { return true; }

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<CaliperMeasureFlowNode>(*this); }
};
