#pragma once

#include <opencv2/opencv.hpp>
#include <QJsonArray>
#include <QJsonObject>
#include <string>
#include <vector>

/**
 * @brief ROI 业务角色枚举（对标工业视觉标准：定位、识别、屏蔽、测量）
 */
enum class RoiRole
{
    Locating = 0,     // 定位 ROI（搜索定位目标、输出位置修正基准）
    Inspection = 1,   // 识别/检测 ROI（跟随位置修正后识别缺陷、计数或特征）
    ExcludeMask = 2,  // 屏蔽 ROI（排除干扰字符、反光孔洞等区域）
    Measurement = 3   // 测量 ROI（卡尺、距离、角度与直径测量区域）
};

/**
 * @brief ROI 几何形状枚举
 */
enum class RoiShapeType
{
    Rectangle = 0,    // 轴对齐矩形
    RotatedRect = 1,  // 旋转矩形
    Circle = 2,       // 圆形
    Ring = 3,         // 圆环
    Polygon = 4       // 任意多边形
};

/**
 * @brief 位置修正坐标系与位姿结构体 (Fixture Pose)
 *
 * 用于从定位节点向识别/测量/屏蔽 ROI 传递刚体平移与旋转修正信息。
 */
struct FixturePose
{
    bool Valid = false;
    cv::Point2d Center{0.0, 0.0};
    double AngleDeg = 0.0;
    double Scale = 1.0;
    double Score = 0.0;

    bool HasReference = false;
    cv::Point2d RefCenter{0.0, 0.0};
    double RefAngleDeg = 0.0;
    double RefScale = 1.0;

    /**
     * @brief 序列化为 JSON 对象
     * @return JSON 对象
     */
    QJsonObject ToJson() const;

    /**
     * @brief 从 JSON 对象反序列化
     * @param obj JSON 对象
     * @return 解析后的位姿结构体
     */
    static FixturePose FromJson(const QJsonObject& obj);
};

/**
 * @brief 统一 ROI 区域模型
 *
 * 支持 4 类业务角色与 5 种几何形态，并支持绑定上游定位基准实现仿射位置修正跟随。
 */
struct RoiRegion
{
    std::string Id;
    std::string Name;
    RoiRole Role = RoiRole::Inspection;
    RoiShapeType Shape = RoiShapeType::Rectangle;
    bool Enabled = true;

    // 核心几何参数（在基准示教坐标系或原始图像坐标系下定义）
    cv::Point2d Center{100.0, 100.0};
    double Width = 120.0;
    double Height = 80.0;
    double AngleDeg = 0.0;
    double OuterRadius = 60.0;
    double InnerRadius = 25.0;
    std::vector<cv::Point2d> PolygonPoints;

    // 位置修正绑定配置
    bool BindToFixture = false;
    std::string FixtureNodeId;
    bool RecordedInReferenceSpace = false;

    /**
     * @brief 序列化为 JSON 对象
     * @return JSON 对象
     */
    QJsonObject ToJson() const;

    /**
     * @brief 从 JSON 对象反序列化
     * @param obj JSON 对象
     * @return 解析后的 ROI 对象
     */
    static RoiRegion FromJson(const QJsonObject& obj);
};

/**
 * @brief ROI 角色转中文展示文本
 * @param role ROI 角色
 * @return 中文名称
 */
std::string RoiRoleToDisplayName(RoiRole role);

/**
 * @brief ROI 形状转中文展示文本
 * @param shape ROI 几何形状
 * @return 中文名称
 */
std::string RoiShapeTypeToDisplayName(RoiShapeType shape);

/**
 * @brief 位置修正与 ROI 几何栅格化工具类
 */
class FixtureTransformUtils
{
public:
    /**
     * @brief 计算从示教基准位姿到当前实时位姿的 2x3 仿射矩阵
     * @param pose 包含基准位姿与当前位姿的 FixturePose
     * @return 2x3 仿射矩阵；若未包含有效基准或定位无效则返回单位矩阵
     */
    static cv::Matx23d ComputeAffine(const FixturePose& pose);

    /**
     * @brief 对单个 2D 点应用 2x3 仿射矩阵
     * @param pt 输入点
     * @param m 2x3 仿射矩阵
     * @return 变换后的点
     */
    static cv::Point2d ApplyAffinePoint(const cv::Point2d& pt, const cv::Matx23d& m);

    /**
     * @brief 计算从当前实时位姿逆变换回示教基准位姿的 2x3 仿射矩阵
     * @param pose 包含基准位姿与当前位姿的 FixturePose
     * @return 逆向 2x3 仿射矩阵；若未包含有效基准或定位无效则返回单位矩阵
     */
    static cv::Matx23d ComputeInverseAffine(const FixturePose& pose);

    /**
     * @brief 根据定位位姿对 ROI 进行位置修正变换（平移、旋转、缩放）
     * @param refRoi 示教坐标系下的原始 ROI
     * @param pose 当前定位节点输出的位姿
     * @return 变换后的当前图像坐标系 ROI
     */
    static RoiRegion TransformRoi(const RoiRegion& refRoi, const FixturePose& pose);

    /**
     * @brief 将当前图像坐标系中编辑后的 ROI 逆变换回示教基准坐标系
     * @param dispRoi 当前图像坐标系下修改后的 ROI
     * @param pose 当前定位节点输出的位姿
     * @param originalShape 原始 ROI 的几何形状类型
     * @return 映射回基准坐标系（或未启用跟随时保持不变）的 ROI
     */
    static RoiRegion InverseTransformRoi(
        const RoiRegion& dispRoi,
        const FixturePose& pose,
        RoiShapeType originalShape);

    /**
     * @brief 计算 ROI 的轴对齐外接矩形并裁剪到图像边界内
     * @param roi 目标 ROI
     * @param imageBounds 图像尺寸
     * @return 有效外接矩形
     */
    static cv::Rect ComputeBoundingRect(const RoiRegion& roi, const cv::Size& imageBounds);

    /**
     * @brief 将单个 ROI 光栅化为 CV_8UC1 二值掩码（255 表示 ROI 内部）
     * @param roi 目标 ROI
     * @param maskSize 掩码图像尺寸
     * @return CV_8UC1 掩码
     */
    static cv::Mat RasterizeRoiMask(const RoiRegion& roi, const cv::Size& maskSize);

    /**
     * @brief 合成多个 ROI（正选区减去 ExcludeMask 屏蔽区）生成最终掩码
     * @param rois ROI 列表
     * @param maskSize 掩码尺寸
     * @param pose 可选位置修正位姿指针（非空且有效时对绑定 ROI 执行变换）
     * @param targetRole 若指定非空，仅纳入匹配角色与 ExcludeMask 的 ROI
     * @return 合成后的 CV_8UC1 二值掩码
     */
    static cv::Mat RasterizeCompositeMask(
        const std::vector<RoiRegion>& rois,
        const cv::Size& maskSize,
        const FixturePose* pose = nullptr,
        const RoiRole* targetRole = nullptr);

    /**
     * @brief 提取并仿射拉正单个识别/测量 ROI 子图（支持叠加屏蔽 ROI 置黑）
     * @param sourceImage 输入源图
     * @param roi 目标识别或测量 ROI
     * @param pose 可选定位位姿指针
     * @param excludeMasks 屏蔽 ROI 列表
     * @param outPatch 输出裁剪/拉正后的子图
     * @param outPatchToSource 可选输出子图坐标到源图坐标的映射信息（逆仿射）
     * @return 成功返回 true，ROI 无效或越界返回 false
     */
    static bool ExtractAlignedRoiPatch(
        const cv::Mat& sourceImage,
        const RoiRegion& roi,
        const FixturePose* pose,
        const std::vector<RoiRegion>& excludeMasks,
        cv::Mat& outPatch,
        cv::Matx23d* outPatchToSource = nullptr);

    /**
     * @brief 在可视化图像上绘制 ROI 轮廓与标签（按角色区分颜色）
     * @param canvas 绘制画布（BGR）
     * @param roi 待绘制 ROI
     * @param pose 可选位置修正位姿
     */
    static void DrawRoiOverlay(cv::Mat& canvas, const RoiRegion& roi, const FixturePose* pose = nullptr);
};
