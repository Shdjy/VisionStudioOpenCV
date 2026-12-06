#pragma once

#include "IFlowNode.h"
#include "OpRegistry.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief 流程图节点元数据描述结构
 */
struct FlowNodeMeta
{
    std::string TypeName;
    std::string DisplayName;
    std::string Description;
    OpCategory Category = OpCategory::ImageFilter;
    bool IsNativeFlowNode = false;
    bool SupportsRoi = false;
    bool SupportsTeach = false;
    std::vector<PortDescriptor> InputPorts;
    std::vector<PortDescriptor> OutputPorts;
};

/**
 * @brief 统一流程图节点工厂中心 (整合新原生 DAG 节点与旧版 60+ OpenCV 算子)
 */
class FlowNodeRegistry
{
public:
    using CreatorFunc = std::function<std::unique_ptr<IFlowNode>()>;

    static FlowNodeRegistry& Instance()
    {
        static FlowNodeRegistry instance;
        return instance;
    }

    /**
     * @brief 注册原生 IFlowNode 节点类型
     */
    template <typename T>
    void RegisterNative()
    {
        auto temp = std::make_unique<T>();
        FlowNodeMeta meta;
        meta.TypeName = temp->GetTypeName();
        meta.DisplayName = temp->GetDisplayName();
        meta.Description = temp->GetDescription();
        meta.Category = temp->GetCategory();
        meta.IsNativeFlowNode = true;
        meta.SupportsRoi = temp->SupportsRoi();
        meta.SupportsTeach = temp->SupportsTeach();
        meta.InputPorts = temp->GetInputPorts();
        meta.OutputPorts = temp->GetOutputPorts();

        _nativeMeta[meta.TypeName] = meta;
        _nativeCreators[meta.TypeName] = []() -> std::unique_ptr<IFlowNode> {
            return std::make_unique<T>();
        };
    }

    /**
     * @brief 注册所有内建原生节点并确保旧版算子库已初始化
     */
    void RegisterAllBuiltinNodes();

    /**
     * @brief 根据类型名创建 IFlowNode 实例（优先匹配原生节点，其次通过适配器包装旧版算子）
     * @param typeName 节点/算子唯一英文标识名
     * @return 节点实例，未找到返回 nullptr
     */
    std::unique_ptr<IFlowNode> Create(const std::string& typeName) const;

    /**
     * @brief 检查类型名是否已注册（含旧版算子）
     * @param typeName 类型标识名
     * @return 已注册返回 true
     */
    bool Has(const std::string& typeName) const;

    /**
     * @brief 获取所有可用节点元数据（原生节点 + 适配器算子）
     * @return 元数据列表
     */
    std::vector<FlowNodeMeta> GetAllNodes() const;

    /**
     * @brief 按分类筛选可用节点元数据
     * @param category 算子分类
     * @return 该分类下节点列表
     */
    std::vector<FlowNodeMeta> GetNodesByCategory(OpCategory category) const;

    /**
     * @brief 关键字搜索节点（匹配英文名、中文名与描述）
     * @param keyword 搜索关键词
     * @return 匹配的节点元数据列表
     */
    std::vector<FlowNodeMeta> SearchNodes(const std::string& keyword) const;

    /**
     * @brief 导出所有可用节点元信息（含端口协议）供 AI 知识库与提示词使用
     * @return 摘要描述字符串
     */
    std::string ExportPromptCatalogString() const;

private:
    FlowNodeRegistry() = default;
    ~FlowNodeRegistry() = default;
    FlowNodeRegistry(const FlowNodeRegistry&) = delete;
    FlowNodeRegistry& operator=(const FlowNodeRegistry&) = delete;

    std::map<std::string, FlowNodeMeta> _nativeMeta;
    std::map<std::string, CreatorFunc> _nativeCreators;
};
