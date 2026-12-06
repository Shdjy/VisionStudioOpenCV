#pragma once

#include "../FlowNodeBase.h"

/**
 * @brief 图像源输入节点 (Image Source)
 *
 * 流程图起始节点，向后续分支广播主测试图像（或绑定离线文件图像）。
 */
class ImageSourceFlowNode : public FlowNodeBase
{
public:
    ImageSourceFlowNode();
    ~ImageSourceFlowNode() override = default;

    std::string GetTypeName() const override { return "ImageSource"; }
    std::string GetDisplayName() const override { return "📷 图像源 (Image Source)"; }
    OpCategory GetCategory() const override { return OpCategory::RoiAndFixture; }
    std::string GetDescription() const override { return "流程图图像入口节点，输出当前测试原图或指定文件图像供多个分支订阅。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;
    bool SetParameter(const std::string& name, const std::variant<int, double, bool, std::string>& value) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<ImageSourceFlowNode>(*this); }
};

/**
 * @brief 模板定位与位置修正算子 (Template Locate & Fixture)
 *
 * 支持基准图模板示教、定位 ROI 搜索限定与角度粗搜，输出强类型 FixturePose 位置修正基准。
 */
class TemplateLocateFlowNode : public FlowNodeBase
{
public:
    TemplateLocateFlowNode();
    ~TemplateLocateFlowNode() override = default;

    std::string GetTypeName() const override { return "TemplateLocate"; }
    std::string GetDisplayName() const override { return "📍 模板定位与位置修正 (Template Locate)"; }
    OpCategory GetCategory() const override { return OpCategory::RoiAndFixture; }
    std::string GetDescription() const override { return "在定位 ROI 内搜索示教模板，支持角度旋转搜索与位置修正坐标系 (FixturePose) 输出。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override { return true; }
    bool SupportsTeach() const override { return true; }
    bool TeachFromImage(const cv::Mat& refImage, std::string& errorMsg) override;
    bool HasTeachData() const override { return !_templatePatch.empty() && _refPose.HasReference; }

    void SaveExtraState(QJsonObject& obj) const override;
    void LoadExtraState(const QJsonObject& obj) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override;

private:
    cv::Mat _templatePatch;
    FixturePose _refPose;
};

/**
 * @brief 圆定位与位置修正算子 (Circle Locate & Fixture)
 *
 * 在定位 ROI 内拟合目标圆心与半径，支持基准圆心示教并输出位置修正坐标系。
 */
class CircleLocateFlowNode : public FlowNodeBase
{
public:
    CircleLocateFlowNode();
    ~CircleLocateFlowNode() override = default;

    std::string GetTypeName() const override { return "CircleLocate"; }
    std::string GetDisplayName() const override { return "⭕ 圆定位与位置修正 (Circle Locate)"; }
    OpCategory GetCategory() const override { return OpCategory::RoiAndFixture; }
    std::string GetDescription() const override { return "在定位 ROI 内提取圆形特征与圆心，输出稳定定位点与 FixturePose 位置修正基准。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override { return true; }
    bool SupportsTeach() const override { return true; }
    bool TeachFromImage(const cv::Mat& refImage, std::string& errorMsg) override;
    bool HasTeachData() const override { return _refPose.HasReference; }

    void SaveExtraState(QJsonObject& obj) const override;
    void LoadExtraState(const QJsonObject& obj) override;

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override;

private:
    FixturePose _refPose;
    bool FindBestCircle(const cv::Mat& gray, const cv::Rect& searchRect, cv::Point2d& outCenter, double& outRadius) const;
};

/**
 * @brief 通用识别 ROI 位置修正提取算子 (ROI Extract & Fixture)
 *
 * 接收图像与定位节点输出的 FixturePose，对识别 ROI 进行平移旋转仿射跟随并拉正裁剪输出，
 * 同时支持叠加屏蔽 ROI (ExcludeMask) 剔除干扰区，使所有标准 OpenCV 算子可直接复用。
 */
class RoiExtractFixtureFlowNode : public FlowNodeBase
{
public:
    RoiExtractFixtureFlowNode();
    ~RoiExtractFixtureFlowNode() override = default;

    std::string GetTypeName() const override { return "RoiExtractFixture"; }
    std::string GetDisplayName() const override { return "✂️ 识别 ROI 位置修正提取 (ROI Fixture Extract)"; }
    OpCategory GetCategory() const override { return OpCategory::RoiAndFixture; }
    std::string GetDescription() const override { return "绑定上游定位坐标系，自动仿射跟随、拉正裁剪识别 ROI 并叠加屏蔽区，输出子图给后续 OpenCV 算子。"; }
    std::string GetPrincipleDoc() const override;

    std::vector<PortDescriptor> GetInputPorts() const override;
    std::vector<PortDescriptor> GetOutputPorts() const override;
    bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) override;

    bool SupportsRoi() const override { return true; }

    std::string GenerateCppCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::string GeneratePythonCode(const std::map<std::string, std::string>& inputVars, const std::map<std::string, std::string>& outputVars) const override;
    std::unique_ptr<IFlowNode> Clone() const override { return std::make_unique<RoiExtractFixtureFlowNode>(*this); }
};
