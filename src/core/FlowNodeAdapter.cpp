#include "FlowNodeAdapter.h"
#include "PipelineContext.h"

LegacyOpFlowNodeAdapter::LegacyOpFlowNodeAdapter(std::unique_ptr<IOpNode> opNode)
    : _opNode(std::move(opNode))
{
}

std::string LegacyOpFlowNodeAdapter::GetTypeName() const
{
    return _opNode ? _opNode->GetName() : "InvalidOp";
}

std::string LegacyOpFlowNodeAdapter::GetDisplayName() const
{
    return _opNode ? _opNode->GetDisplayName() : "无效算子";
}

OpCategory LegacyOpFlowNodeAdapter::GetCategory() const
{
    return _opNode ? _opNode->GetCategory() : OpCategory::ImageFilter;
}

std::string LegacyOpFlowNodeAdapter::GetDescription() const
{
    return _opNode ? _opNode->GetDescription() : "";
}

std::string LegacyOpFlowNodeAdapter::GetPrincipleDoc() const
{
    return _opNode ? _opNode->GetPrincipleDoc() : "";
}

std::vector<PortDescriptor> LegacyOpFlowNodeAdapter::GetInputPorts() const
{
    std::vector<PortDescriptor> ports;
    ports.push_back({ "in", "输入图像", PortDataType::Image, true });

    if (_opNode)
    {
        const std::string& opName = _opNode->GetName();
        if (opName == "BlendWithSource" || opName == "MaskApply")
        {
            ports.push_back({ "secondary", "参考/掩码图", PortDataType::Image, false });
        }
    }
    return ports;
}

std::vector<PortDescriptor> LegacyOpFlowNodeAdapter::GetOutputPorts() const
{
    std::vector<PortDescriptor> ports;
    ports.push_back({ "out", "输出图像", PortDataType::Image, true });

    if (_opNode)
    {
        const std::string& opName = _opNode->GetName();
        if (opName == "FindContours" || opName == "RansacFitCircle" ||
            opName == "MatchTemplate" || opName == "BarcodeQrDetector" ||
            opName == "ImageStatistics" || opName == "MomentsHu")
        {
            ports.push_back({ "measurements", "测量与特征数据", PortDataType::Measurements, false });
        }
    }
    return ports;
}

bool LegacyOpFlowNodeAdapter::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    if (!_opNode)
    {
        errorMsg = "底层算子实例为空";
        return false;
    }

    cv::Mat inImg = input.GetImageOrFallback("in", true);
    if (inImg.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    // 若连接了双图输入端口，兼容同步至上下文以支持旧版双图算子
    const FlowPortPacket* secPkt = input.FindPort("secondary");
    if (secPkt != nullptr && secPkt->Type == PortDataType::Image && !secPkt->GetImage().empty())
    {
        PipelineContext::Instance().SetBranch("Main", secPkt->GetImage());
        PipelineContext::Instance().SetBranch("主流水线", secPkt->GetImage());
    }

    cv::Mat outImg;
    if (!_opNode->Process(inImg, outImg, errorMsg))
    {
        return false;
    }

    output.SetPort("out", FlowPortPacket::FromImage(outImg));
    output.PreviewImage = outImg;
    output.StructuredResults = _opNode->GetResults();
    output.Verdict = NodeVerdictStatus::Neutral;

    // 自动把传统算子的 OpResultItem 映射为 Measurements JSON 端口供下游逻辑判定节点订阅
    if (!output.StructuredResults.empty())
    {
        QJsonObject measObj;
        for (const auto& item : output.StructuredResults)
        {
            if (std::holds_alternative<std::int64_t>(item.Value))
            {
                measObj[QString::fromStdString(item.Name)] = static_cast<qint64>(std::get<std::int64_t>(item.Value));
            }
            else if (std::holds_alternative<double>(item.Value))
            {
                measObj[QString::fromStdString(item.Name)] = std::get<double>(item.Value);
            }
            else if (std::holds_alternative<bool>(item.Value))
            {
                measObj[QString::fromStdString(item.Name)] = std::get<bool>(item.Value);
            }
            else if (std::holds_alternative<std::string>(item.Value))
            {
                measObj[QString::fromStdString(item.Name)] = QString::fromStdString(std::get<std::string>(item.Value));
            }
        }
        output.SetPort("measurements", FlowPortPacket::FromMeasurements(measObj));
    }

    return true;
}

std::vector<OpParameter>& LegacyOpFlowNodeAdapter::GetParameters()
{
    return _opNode ? _opNode->GetParameters() : _emptyParams;
}

const std::vector<OpParameter>& LegacyOpFlowNodeAdapter::GetParameters() const
{
    return _opNode ? _opNode->GetParameters() : _emptyParams;
}

bool LegacyOpFlowNodeAdapter::SetParameter(
    const std::string& name,
    const std::variant<int, double, bool, std::string>& value)
{
    return _opNode ? _opNode->SetParameter(name, value) : false;
}

OpParameter* LegacyOpFlowNodeAdapter::FindParameter(const std::string& name)
{
    return _opNode ? _opNode->FindParameter(name) : nullptr;
}

const std::vector<OpResultItem>& LegacyOpFlowNodeAdapter::GetLastResults() const
{
    return _opNode ? _opNode->GetResults() : _emptyResults;
}

std::string LegacyOpFlowNodeAdapter::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    if (!_opNode)
    {
        return "";
    }
    std::string inVar = "src";
    auto inIt = inputVars.find("in");
    if (inIt != inputVars.end() && !inIt->second.empty())
    {
        inVar = inIt->second;
    }

    std::string outVar = "dst";
    auto outIt = outputVars.find("out");
    if (outIt != outputVars.end() && !outIt->second.empty())
    {
        outVar = outIt->second;
    }

    return _opNode->GenerateCppCode(inVar, outVar);
}

std::string LegacyOpFlowNodeAdapter::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    if (!_opNode)
    {
        return "";
    }
    std::string inVar = "src";
    auto inIt = inputVars.find("in");
    if (inIt != inputVars.end() && !inIt->second.empty())
    {
        inVar = inIt->second;
    }

    std::string outVar = "dst";
    auto outIt = outputVars.find("out");
    if (outIt != outputVars.end() && !outIt->second.empty())
    {
        outVar = outIt->second;
    }

    return _opNode->GeneratePythonCode(inVar, outVar);
}

std::unique_ptr<IFlowNode> LegacyOpFlowNodeAdapter::Clone() const
{
    if (!_opNode)
    {
        return nullptr;
    }
    return std::make_unique<LegacyOpFlowNodeAdapter>(_opNode->Clone());
}
