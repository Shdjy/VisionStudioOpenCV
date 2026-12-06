#pragma once

#include "RoiModel.h"
#include "IOpNode.h"
#include <opencv2/opencv.hpp>
#include <QJsonObject>
#include <QJsonArray>
#include <string>
#include <vector>
#include <variant>
#include <map>

/**
 * @brief 流程图端口数据类型枚举
 */
enum class PortDataType
{
    Image = 0,         // 图像矩阵 (cv::Mat)
    FixturePose = 1,   // 位置修正坐标系 (FixturePose)
    RoiCollection = 2, // ROI 区域集合 (std::vector<RoiRegion>)
    Contours = 3,      // 轮廓集合 (std::vector<std::vector<cv::Point>>)
    Detections = 4,    // 结构化目标/缺陷集合 (FlowInspectionPayload)
    Measurements = 5,  // 几何测量键值对 (QJsonObject)
    Bool = 6,          // 布尔判定与控制流信号 (bool)
    Numeric = 7,       // 标量数值 (double)
    String = 8         // 文本/解码结果 (std::string)
};

/**
 * @brief 获取端口数据类型的中文显示名称
 * @param type 端口数据类型
 * @return 显示名称
 */
inline std::string PortDataTypeToString(PortDataType type)
{
    switch (type)
    {
        case PortDataType::Image:
            return "图像 (Image)";
        case PortDataType::FixturePose:
            return "位姿基准 (Fixture)";
        case PortDataType::RoiCollection:
            return "ROI 集合 (ROIs)";
        case PortDataType::Contours:
            return "轮廓集 (Contours)";
        case PortDataType::Detections:
            return "检测集 (Detections)";
        case PortDataType::Measurements:
            return "测量值 (Measurements)";
        case PortDataType::Bool:
            return "布尔信号 (Bool)";
        case PortDataType::Numeric:
            return "数值 (Numeric)";
        case PortDataType::String:
            return "文本 (String)";
        default:
            return "未知类型";
    }
}

/**
 * @brief 获取端口数据类型对应的 UI 连线十六进制颜色
 * @param type 端口数据类型
 * @return 颜色字符串
 */
inline std::string PortDataTypeToColorHex(PortDataType type)
{
    switch (type)
    {
        case PortDataType::Image:
            return "#4FC3F7"; // 浅蓝：图像流
        case PortDataType::FixturePose:
            return "#FFB74D"; // 橙金：位姿基准
        case PortDataType::RoiCollection:
            return "#81C784"; // 翠绿：ROI 集合
        case PortDataType::Contours:
            return "#BA68C8"; // 紫罗兰：轮廓
        case PortDataType::Detections:
            return "#E57373"; // 珊瑚红：目标/缺陷集
        case PortDataType::Measurements:
            return "#FFD54F"; // 柠檬黄：测量数据
        case PortDataType::Bool:
            return "#F06292"; // 玫红：布尔/控制信号
        case PortDataType::Numeric:
            return "#4DB6AC"; // 青绿：数值
        case PortDataType::String:
            return "#A1887F"; // 棕灰：文本
        default:
            return "#B0BEC5";
    }
}

/**
 * @brief 端口描述元数据
 */
struct PortDescriptor
{
    std::string Name;                         // 内部端口名 (如 "in", "out", "fixture")
    std::string DisplayName;                  // UI 显示名 (如 "输入图像", "输出位姿")
    PortDataType Type = PortDataType::Image;  // 端口数据类型
    bool Required = true;                     // 输入端口是否为必需连接
};

/**
 * @brief Core 层结构化目标检测项（与 Detection 层解耦）
 */
struct FlowDetectedObject
{
    cv::Rect2f Rect;
    int ClassId = 0;
    float Confidence = 1.0f;
    std::string Label;
    cv::Point2f Center;
    double Area = 0.0;
    double AspectRatio = 1.0;
    double Circularity = 1.0;
};

/**
 * @brief Core 层结构化表面缺陷项（与 Detection 层解耦）
 */
struct FlowDefectItem
{
    std::string DefectType;
    std::string DefectDisplayName;
    float Confidence = 1.0f;
    cv::Rect BoundingBox;
    cv::Mat Mask;
    double Area = 0.0;
    double Length = 0.0;
    double Width = 0.0;
    double AspectRatio = 1.0;
    double Angle = 0.0;
    bool IsNG = false;
    std::string RuleTriggered;
};

/**
 * @brief 流程图节点产出的结构化质检载体
 */
struct FlowInspectionPayload
{
    std::vector<FlowDetectedObject> Objects;
    std::vector<FlowDefectItem> Defects;
    QJsonObject Measurements;
    QJsonObject Statistics;
};

/**
 * @brief 节点运行状态与判定枚举
 */
enum class NodeVerdictStatus
{
    Neutral = 0, // 普通处理节点（无 OK/NG 业务判定）
    Pass = 1,    // 判定合格 (OK)
    Fail = 2,    // 判定不合格 (NG)
    Skipped = 3, // 因分支未激活或禁用而被跳过
    Error = 4    // 算子执行异常
};

/**
 * @brief 强类型端口数据包
 */
struct FlowPortPacket
{
    using VariantType = std::variant<
        cv::Mat,
        FixturePose,
        std::vector<RoiRegion>,
        std::vector<std::vector<cv::Point>>,
        FlowInspectionPayload,
        QJsonObject,
        bool,
        double,
        std::string>;

    PortDataType Type = PortDataType::Image;
    bool Valid = false;
    VariantType Value;

    static FlowPortPacket FromImage(const cv::Mat& img)
    {
        FlowPortPacket p;
        p.Type = PortDataType::Image;
        p.Valid = !img.empty();
        p.Value = img;
        return p;
    }

    static FlowPortPacket FromFixture(const FixturePose& pose)
    {
        FlowPortPacket p;
        p.Type = PortDataType::FixturePose;
        p.Valid = pose.Valid;
        p.Value = pose;
        return p;
    }

    static FlowPortPacket FromRois(const std::vector<RoiRegion>& rois)
    {
        FlowPortPacket p;
        p.Type = PortDataType::RoiCollection;
        p.Valid = !rois.empty();
        p.Value = rois;
        return p;
    }

    static FlowPortPacket FromContours(const std::vector<std::vector<cv::Point>>& contours)
    {
        FlowPortPacket p;
        p.Type = PortDataType::Contours;
        p.Valid = true;
        p.Value = contours;
        return p;
    }

    static FlowPortPacket FromInspection(const FlowInspectionPayload& payload)
    {
        FlowPortPacket p;
        p.Type = PortDataType::Detections;
        p.Valid = true;
        p.Value = payload;
        return p;
    }

    static FlowPortPacket FromMeasurements(const QJsonObject& obj)
    {
        FlowPortPacket p;
        p.Type = PortDataType::Measurements;
        p.Valid = true;
        p.Value = obj;
        return p;
    }

    static FlowPortPacket FromBool(bool val)
    {
        FlowPortPacket p;
        p.Type = PortDataType::Bool;
        p.Valid = true;
        p.Value = val;
        return p;
    }

    static FlowPortPacket FromNumeric(double val)
    {
        FlowPortPacket p;
        p.Type = PortDataType::Numeric;
        p.Valid = true;
        p.Value = val;
        return p;
    }

    static FlowPortPacket FromString(const std::string& val)
    {
        FlowPortPacket p;
        p.Type = PortDataType::String;
        p.Valid = true;
        p.Value = val;
        return p;
    }

    cv::Mat GetImage() const
    {
        if (std::holds_alternative<cv::Mat>(Value))
        {
            return std::get<cv::Mat>(Value);
        }
        return cv::Mat();
    }

    FixturePose GetFixture() const
    {
        if (std::holds_alternative<FixturePose>(Value))
        {
            return std::get<FixturePose>(Value);
        }
        return FixturePose();
    }

    std::vector<RoiRegion> GetRois() const
    {
        if (std::holds_alternative<std::vector<RoiRegion>>(Value))
        {
            return std::get<std::vector<RoiRegion>>(Value);
        }
        return {};
    }

    std::vector<std::vector<cv::Point>> GetContours() const
    {
        if (std::holds_alternative<std::vector<std::vector<cv::Point>>>(Value))
        {
            return std::get<std::vector<std::vector<cv::Point>>>(Value);
        }
        return {};
    }

    FlowInspectionPayload GetInspection() const
    {
        if (std::holds_alternative<FlowInspectionPayload>(Value))
        {
            return std::get<FlowInspectionPayload>(Value);
        }
        return {};
    }

    QJsonObject GetMeasurements() const
    {
        if (std::holds_alternative<QJsonObject>(Value))
        {
            return std::get<QJsonObject>(Value);
        }
        return QJsonObject();
    }

    bool GetBool() const
    {
        if (std::holds_alternative<bool>(Value))
        {
            return std::get<bool>(Value);
        }
        if (std::holds_alternative<double>(Value))
        {
            return std::abs(std::get<double>(Value)) > 1e-9;
        }
        return false;
    }

    double GetNumeric() const
    {
        if (std::holds_alternative<double>(Value))
        {
            return std::get<double>(Value);
        }
        if (std::holds_alternative<bool>(Value))
        {
            return std::get<bool>(Value) ? 1.0 : 0.0;
        }
        return 0.0;
    }

    std::string GetString() const
    {
        if (std::holds_alternative<std::string>(Value))
        {
            return std::get<std::string>(Value);
        }
        return "";
    }
};
