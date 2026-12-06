#pragma once

#include "FlowPortData.h"
#include "IOpNode.h"
#include <QJsonObject>
#include <map>
#include <memory>
#include <string>
#include <vector>

/**
 * @brief 单个流程图节点执行输入集合
 */
struct FlowNodeInput
{
    cv::Mat SourceImage;                            // 工程原始输入图像（用于兜底或全局参照）
    std::map<std::string, FlowPortPacket> Ports;    // 按输入端口名索引的数据包
    std::vector<FlowPortPacket> UpstreamPackets;    // 按连接顺序收集的通用输入包（供汇总类节点使用）

    /**
     * @brief 获取指定名称端口的数据包指针
     * @param portName 端口名称
     * @return 数据包指针；不存在返回 nullptr
     */
    const FlowPortPacket* FindPort(const std::string& portName) const
    {
        auto it = Ports.find(portName);
        if (it != Ports.end())
        {
            return &it->second;
        }
        return nullptr;
    }

    /**
     * @brief 获取指定端口的图像，若缺失可选择回退到默认图
     * @param portName 端口名称
     * @param fallbackToSource 是否回退到工程原图
     * @return 图像 Mat
     */
    cv::Mat GetImageOrFallback(const std::string& portName = "in", bool fallbackToSource = true) const
    {
        const FlowPortPacket* pkt = FindPort(portName);
        if (pkt != nullptr && pkt->Type == PortDataType::Image)
        {
            cv::Mat img = pkt->GetImage();
            if (!img.empty())
            {
                return img;
            }
        }
        return fallbackToSource ? SourceImage : cv::Mat();
    }
};

/**
 * @brief 单个流程图节点执行输出集合
 */
struct FlowNodeOutput
{
    std::map<std::string, FlowPortPacket> Ports;             // 节点输出端口数据包映射
    cv::Mat PreviewImage;                                    // 节点叠加 ROI/结果后的主视口预览图
    NodeVerdictStatus Verdict = NodeVerdictStatus::Neutral;  // 节点本身判定状态 (OK/NG/Neutral)
    std::string VerdictReason;                               // 判定原因说明
    std::vector<OpResultItem> StructuredResults;             // 结构化测量与统计结果
    FlowInspectionPayload InspectionPayload;                 // 结构化目标/缺陷集合
    std::map<std::string, bool> BranchActivations;           // 控制流输出端口激活映射（空则默认全激活）

    /**
     * @brief 写入输出端口数据包
     * @param portName 端口名称
     * @param packet 数据包
     */
    void SetPort(const std::string& portName, const FlowPortPacket& packet)
    {
        Ports[portName] = packet;
    }

    /**
     * @brief 判断指定输出端口在控制流上是否激活（用于条件分支跳过）
     * @param portName 输出端口名
     * @return 激活返回 true
     */
    bool IsBranchActive(const std::string& portName) const
    {
        auto it = BranchActivations.find(portName);
        if (it != BranchActivations.end())
        {
            return it->second;
        }
        return true;
    }
};

/**
 * @brief DAG 流程图节点抽象接口 (ISP / DIP)
 *
 * 统一封装传统 OpenCV 图像处理算子、定位/位置修正算子、识别算子以及逻辑与 NG 判定算子。
 */
class IFlowNode
{
public:
    virtual ~IFlowNode() = default;

    /**
     * @brief 获取节点唯一类型标识名
     * @return 英文标识名 (如 "GaussianBlur", "RoiExtractFixture", "ThresholdCompare")
     */
    virtual std::string GetTypeName() const = 0;

    /**
     * @brief 获取节点中文展示名称
     * @return 中文展示名
     */
    virtual std::string GetDisplayName() const = 0;

    /**
     * @brief 获取节点所属分类
     * @return 算子分类枚举
     */
    virtual OpCategory GetCategory() const = 0;

    /**
     * @brief 获取节点功能简要描述
     * @return 功能描述字符串
     */
    virtual std::string GetDescription() const = 0;

    /**
     * @brief 获取教学原理说明文档 (Markdown)
     * @return 原理文档文本
     */
    virtual std::string GetPrincipleDoc() const = 0;

    /**
     * @brief 获取节点输入端口列表定义
     * @return 输入端口元数据列表
     */
    virtual std::vector<PortDescriptor> GetInputPorts() const = 0;

    /**
     * @brief 获取节点输出端口列表定义
     * @return 输出端口元数据列表
     */
    virtual std::vector<PortDescriptor> GetOutputPorts() const = 0;

    /**
     * @brief 执行节点计算逻辑
     * @param input 节点输入端口集合与源图
     * @param output 节点输出端口集合、预览图与判定结论
     * @param errorMsg 执行异常时的错误信息
     * @return 执行成功返回 true，失败返回 false
     */
    virtual bool Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg) = 0;

    /**
     * @brief 获取节点参数列表引用
     * @return 参数元数据列表
     */
    virtual std::vector<OpParameter>& GetParameters() = 0;
    virtual const std::vector<OpParameter>& GetParameters() const = 0;

    /**
     * @brief 设置参数值
     * @param name 参数内部名称
     * @param value 目标值
     * @return 设置成功返回 true
     */
    virtual bool SetParameter(const std::string& name, const std::variant<int, double, bool, std::string>& value) = 0;

    /**
     * @brief 查找指定参数
     * @param name 参数名称
     * @return 参数指针，未找到返回 nullptr
     */
    virtual OpParameter* FindParameter(const std::string& name) = 0;

    /**
     * @brief 是否支持交互式 ROI 配置
     * @return 支持返回 true
     */
    virtual bool SupportsRoi() const { return false; }

    /**
     * @brief 获取节点配置的 ROI 列表
     * @return ROI 列表常量引用
     */
    virtual const std::vector<RoiRegion>& GetRois() const
    {
        static const std::vector<RoiRegion> emptyRois;
        return emptyRois;
    }

    /**
     * @brief 设置节点 ROI 列表
     * @param rois 新的 ROI 列表
     */
    virtual void SetRois(const std::vector<RoiRegion>& rois)
    {
        (void)rois;
    }

    /**
     * @brief 是否支持在基准图上示教（Teach）保存模板或基准位姿
     * @return 支持返回 true
     */
    virtual bool SupportsTeach() const { return false; }

    /**
     * @brief 使用给定标准良品图执行基准示教
     * @param refImage 标准基准图像
     * @param errorMsg 失败原因输出
     * @return 示教成功返回 true
     */
    virtual bool TeachFromImage(const cv::Mat& refImage, std::string& errorMsg)
    {
        (void)refImage;
        errorMsg = "当前节点不支持示教功能";
        return false;
    }

    /**
     * @brief 是否已保存有效示教基准数据
     * @return 已示教返回 true
     */
    virtual bool HasTeachData() const { return false; }

    /**
     * @brief 获取最近一次执行的结构化结果（供属性面板与日志展示）
     * @return 结构化结果项列表
     */
    virtual const std::vector<OpResultItem>& GetLastResults() const
    {
        static const std::vector<OpResultItem> emptyResults;
        return emptyResults;
    }

    /**
     * @brief 生成节点级 C++ 代码片段
     * @param inputVars 输入端口到变量名的映射
     * @param outputVars 输出端口到变量名的映射
     * @return C++ 代码片段
     */
    virtual std::string GenerateCppCode(
        const std::map<std::string, std::string>& inputVars,
        const std::map<std::string, std::string>& outputVars) const = 0;

    /**
     * @brief 生成节点级 Python 代码片段
     * @param inputVars 输入端口到变量名的映射
     * @param outputVars 输出端口到变量名的映射
     * @return Python 代码片段
     */
    virtual std::string GeneratePythonCode(
        const std::map<std::string, std::string>& inputVars,
        const std::map<std::string, std::string>& outputVars) const = 0;

    /**
     * @brief 序列化节点扩展状态（如 ROI 列表、示教图像、基准位姿等）到 JSON
     * @param obj 目标 JSON 对象
     */
    virtual void SaveExtraState(QJsonObject& obj) const { (void)obj; }

    /**
     * @brief 从 JSON 加载节点扩展状态
     * @param obj 源 JSON 对象
     */
    virtual void LoadExtraState(const QJsonObject& obj) { (void)obj; }

    /**
     * @brief 若当前节点是旧版 IOpNode 的适配器，返回底层算子指针
     * @return IOpNode 指针或 nullptr
     */
    virtual IOpNode* GetLegacyOpNode() { return nullptr; }
    virtual const IOpNode* GetLegacyOpNode() const { return nullptr; }

    /**
     * @brief 深拷贝克隆独立节点实例
     * @return 克隆实例指针
     */
    virtual std::unique_ptr<IFlowNode> Clone() const = 0;
};
