#include "FlowNodeRegistry.h"
#include "FlowNodeAdapter.h"
#include "operators/RoiFixtureOps.h"
#include "operators/VisionInspectionOps.h"
#include "operators/FindLineCaliperOp.h"
#include "operators/LogicJudgmentOps.h"
#include <algorithm>
#include <sstream>

void FlowNodeRegistry::RegisterAllBuiltinNodes()
{
    OpRegistry::Instance().RegisterAllBuiltinOperators();

    RegisterNative<ImageSourceFlowNode>();
    RegisterNative<TemplateLocateFlowNode>();
    RegisterNative<CircleLocateFlowNode>();
    RegisterNative<RoiExtractFixtureFlowNode>();

    RegisterNative<BlobInspectionFlowNode>();
    RegisterNative<SurfaceDefectFlowNode>();
    RegisterNative<CaliperMeasureFlowNode>();
    RegisterNative<FindLineCaliperFlowNode>();

    RegisterNative<ThresholdCompareFlowNode>();
    RegisterNative<LogicGateFlowNode>();
    RegisterNative<ConditionBranchFlowNode>();
    RegisterNative<FinalVerdictFlowNode>();
}

std::unique_ptr<IFlowNode> FlowNodeRegistry::Create(const std::string& typeName) const
{
    auto it = _nativeCreators.find(typeName);
    if (it != _nativeCreators.end())
    {
        return it->second();
    }

    auto legacyOp = OpRegistry::Instance().Create(typeName);
    if (legacyOp)
    {
        return std::make_unique<LegacyOpFlowNodeAdapter>(std::move(legacyOp));
    }
    return nullptr;
}

bool FlowNodeRegistry::Has(const std::string& typeName) const
{
    if (_nativeCreators.find(typeName) != _nativeCreators.end())
    {
        return true;
    }
    return OpRegistry::Instance().Has(typeName);
}

std::vector<FlowNodeMeta> FlowNodeRegistry::GetAllNodes() const
{
    std::vector<FlowNodeMeta> result;
    result.reserve(_nativeMeta.size() + 80);

    for (const auto& pair : _nativeMeta)
    {
        result.push_back(pair.second);
    }

    const auto legacyAll = OpRegistry::Instance().GetAllOperators();
    for (const auto& op : legacyAll)
    {
        if (_nativeMeta.find(op.Name) != _nativeMeta.end())
        {
            continue;
        }
        FlowNodeMeta meta;
        meta.TypeName = op.Name;
        meta.DisplayName = op.DisplayName;
        meta.Description = op.Description;
        meta.Category = op.Category;
        meta.IsNativeFlowNode = false;
        meta.InputPorts = { { "in", "输入图像", PortDataType::Image, true } };
        meta.OutputPorts = { { "out", "输出图像", PortDataType::Image, true } };
        result.push_back(meta);
    }

    return result;
}

std::vector<FlowNodeMeta> FlowNodeRegistry::GetNodesByCategory(OpCategory category) const
{
    std::vector<FlowNodeMeta> result;
    for (const auto& meta : GetAllNodes())
    {
        if (meta.Category == category)
        {
            result.push_back(meta);
        }
    }
    return result;
}

std::vector<FlowNodeMeta> FlowNodeRegistry::SearchNodes(const std::string& keyword) const
{
    if (keyword.empty())
    {
        return GetAllNodes();
    }

    std::string lowerKey = keyword;
    std::transform(lowerKey.begin(), lowerKey.end(), lowerKey.begin(), ::tolower);

    std::vector<FlowNodeMeta> result;
    for (const auto& meta : GetAllNodes())
    {
        std::string lowerName = meta.TypeName;
        std::string lowerDisp = meta.DisplayName;
        std::string lowerDesc = meta.Description;
        std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);
        std::transform(lowerDisp.begin(), lowerDisp.end(), lowerDisp.begin(), ::tolower);
        std::transform(lowerDesc.begin(), lowerDesc.end(), lowerDesc.begin(), ::tolower);

        if (lowerName.find(lowerKey) != std::string::npos ||
            lowerDisp.find(lowerKey) != std::string::npos ||
            lowerDesc.find(lowerKey) != std::string::npos)
        {
            result.push_back(meta);
        }
    }
    return result;
}

std::string FlowNodeRegistry::ExportPromptCatalogString() const
{
    std::ostringstream oss;
    oss << "=== VisionStudio DAG 节点清单 ===\n";
    for (const auto& pair : _nativeMeta)
    {
        const auto& m = pair.second;
        oss << "- [原生流程节点] " << m.TypeName << " (" << m.DisplayName << "): " << m.Description << "\n";
        oss << "  输入端口: ";
        for (const auto& p : m.InputPorts)
        {
            oss << p.Name << ":" << PortDataTypeToString(p.Type) << " ";
        }
        oss << "| 输出端口: ";
        for (const auto& p : m.OutputPorts)
        {
            oss << p.Name << ":" << PortDataTypeToString(p.Type) << " ";
        }
        oss << "\n";
    }
    oss << OpRegistry::Instance().ExportAllMetadataPromptString();
    return oss.str();
}
