#include "FindLineCaliperOp.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace
{
constexpr double kFindLinePi = 3.14159265358979323846;

struct FittedLineModel
{
    bool Valid = false;
    cv::Point2d Origin{0.0, 0.0};
    cv::Point2d Direction{1.0, 0.0}; // 单位方向向量 (vx, vy)
};

struct CaliperSampleCandidate
{
    int CaliperIndex = 0;
    bool Found = false;
    bool IsOutlier = false;
    cv::Point2d Center{0.0, 0.0};
    cv::Point2d EdgePoint{0.0, 0.0};
    double Contrast = 0.0;
};

/**
 * @brief 双线性插值采样单通道灰度像素；越界或命中屏蔽区时返回 false
 */
bool SampleGrayBilinear(
    const cv::Mat& gray,
    const cv::Mat& excludeMask,
    double x,
    double y,
    double& outValue)
{
    if (x < 0.0 || y < 0.0 || x > static_cast<double>(gray.cols - 1) || y > static_cast<double>(gray.rows - 1))
    {
        return false;
    }

    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, gray.cols - 1);
    const int y1 = std::min(y0 + 1, gray.rows - 1);

    if (!excludeMask.empty())
    {
        if (excludeMask.at<uchar>(y0, x0) > 0 || excludeMask.at<uchar>(y0, x1) > 0 ||
            excludeMask.at<uchar>(y1, x0) > 0 || excludeMask.at<uchar>(y1, x1) > 0)
        {
            return false;
        }
    }

    const double fx = x - static_cast<double>(x0);
    const double fy = y - static_cast<double>(y0);

    const double v00 = static_cast<double>(gray.at<uchar>(y0, x0));
    const double v10 = static_cast<double>(gray.at<uchar>(y0, x1));
    const double v01 = static_cast<double>(gray.at<uchar>(y1, x0));
    const double v11 = static_cast<double>(gray.at<uchar>(y1, x1));

    const double top = v00 + (v10 - v00) * fx;
    const double bottom = v01 + (v11 - v01) * fx;
    outValue = top + (bottom - top) * fy;
    return true;
}

/**
 * @brief 计算点到直线的垂直欧氏距离
 */
double PointToLinePerpDistance(const cv::Point2d& pt, const FittedLineModel& line)
{
    const double dx = pt.x - line.Origin.x;
    const double dy = pt.y - line.Origin.y;
    return std::abs(line.Direction.x * dy - line.Direction.y * dx);
}

/**
 * @brief 规范化直线方向向量，使其位于标准 (-90°, +90°] 半平面且角度无跳变
 */
cv::Point2d NormalizeLineDirection(double vx, double vy)
{
    double norm = std::hypot(vx, vy);
    if (norm < 1e-12)
    {
        return cv::Point2d(1.0, 0.0);
    }
    vx /= norm;
    vy /= norm;
    if (vx < -1e-9 || (std::abs(vx) <= 1e-9 && vy < 0.0))
    {
        vx = -vx;
        vy = -vy;
    }
    return cv::Point2d(vx, vy);
}

/**
 * @brief 正交全最小二乘法直线拟合（2x2 协方差矩阵特征分解，等价于垂直距离平方和最小）
 */
FittedLineModel FitOrthogonalLeastSquares(const std::vector<cv::Point2d>& pts)
{
    FittedLineModel model;
    if (pts.size() < 2)
    {
        return model;
    }

    double sumX = 0.0;
    double sumY = 0.0;
    for (const auto& p : pts)
    {
        sumX += p.x;
        sumY += p.y;
    }
    const double invN = 1.0 / static_cast<double>(pts.size());
    const cv::Point2d mean(sumX * invN, sumY * invN);

    double sxx = 0.0;
    double syy = 0.0;
    double sxy = 0.0;
    for (const auto& p : pts)
    {
        const double dx = p.x - mean.x;
        const double dy = p.y - mean.y;
        sxx += dx * dx;
        syy += dy * dy;
        sxy += dx * dy;
    }

    const double theta = 0.5 * std::atan2(2.0 * sxy, sxx - syy);
    model.Valid = true;
    model.Origin = mean;
    model.Direction = NormalizeLineDirection(std::cos(theta), std::sin(theta));
    return model;
}

/**
 * @brief 确定性全点对 RANSAC 共识估计（点数 <= 60 时遍历所有点对仅需百微秒，完全可复现）
 */
FittedLineModel FindConsensusLineHypothesis(
    const std::vector<cv::Point2d>& pts,
    double inlierDistPx)
{
    FittedLineModel best;
    const size_t n = pts.size();
    if (n < 2)
    {
        return best;
    }
    if (n == 2)
    {
        return FitOrthogonalLeastSquares(pts);
    }

    int bestInliers = -1;
    double bestTruncError = std::numeric_limits<double>::max();
    const double distSqLimit = inlierDistPx * inlierDistPx;

    for (size_t i = 0; i < n; ++i)
    {
        for (size_t j = i + 1; j < n; ++j)
        {
            const double dx = pts[j].x - pts[i].x;
            const double dy = pts[j].y - pts[i].y;
            const double segLen = std::hypot(dx, dy);
            if (segLen < 1e-3)
            {
                continue;
            }

            FittedLineModel cand;
            cand.Valid = true;
            cand.Origin = pts[i];
            cand.Direction = NormalizeLineDirection(dx / segLen, dy / segLen);

            int inlierCount = 0;
            double truncError = 0.0;
            for (size_t k = 0; k < n; ++k)
            {
                const double d = PointToLinePerpDistance(pts[k], cand);
                if (d <= inlierDistPx)
                {
                    ++inlierCount;
                    truncError += d * d;
                }
                else
                {
                    truncError += distSqLimit;
                }
            }

            if (inlierCount > bestInliers ||
                (inlierCount == bestInliers && truncError < bestTruncError))
            {
                bestInliers = inlierCount;
                bestTruncError = truncError;
                best = cand;
            }
        }
    }

    if (!best.Valid)
    {
        return FitOrthogonalLeastSquares(pts);
    }
    return best;
}

/**
 * @brief 将任意通道、位深的图像统一为 CV_8UC1 灰度图
 */
cv::Mat PrepareGray8U(const cv::Mat& src)
{
    if (src.empty())
    {
        return cv::Mat();
    }
    cv::Mat gray;
    if (src.channels() == 4)
    {
        cv::cvtColor(src, gray, cv::COLOR_BGRA2GRAY);
    }
    else if (src.channels() == 3)
    {
        cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    }
    else
    {
        gray = src;
    }

    if (gray.depth() != CV_8U)
    {
        cv::Mat converted;
        gray.convertTo(converted, CV_8U);
        return converted;
    }
    return gray;
}
} // namespace

FindLineCaliperFlowNode::FindLineCaliperFlowNode()
{
    OpParameter numCalipers;
    numCalipers.Name = "numCalipers";
    numCalipers.DisplayName = "卡尺数量 (Num Calipers)";
    numCalipers.Tooltip = "沿期望直线均匀布置的一维边缘卡尺数量";
    numCalipers.Type = ParamType::IntSlider;
    numCalipers.Value = 15;
    numCalipers.MinValue = 3;
    numCalipers.MaxValue = 60;
    numCalipers.Step = 1;
    _params.push_back(numCalipers);

    OpParameter searchAngle;
    searchAngle.Name = "searchAngleDeg";
    searchAngle.DisplayName = "搜索角度 (Search Angle °)";
    searchAngle.Tooltip = "卡尺搜索灰度跃迁的扫描方向角 (0°=向右找竖边, 90°=向下找横边; 有ROI时叠加ROI角度)";
    searchAngle.Type = ParamType::DoubleSlider;
    searchAngle.Value = 0.0;
    searchAngle.MinValue = -180.0;
    searchAngle.MaxValue = 180.0;
    searchAngle.Step = 0.5;
    _params.push_back(searchAngle);

    OpParameter searchLen;
    searchLen.Name = "searchLength";
    searchLen.DisplayName = "搜索长度 (0=自动适配 px)";
    searchLen.Tooltip = "单个卡尺沿搜索箭头的扫描跨度 (设 0 时自动匹配测量 ROI 宽度或图像尺寸)";
    searchLen.Type = ParamType::IntSlider;
    searchLen.Value = 0;
    searchLen.MinValue = 0;
    searchLen.MaxValue = 1500;
    searchLen.Step = 10;
    _params.push_back(searchLen);

    OpParameter caliperWidth;
    caliperWidth.Name = "caliperWidth";
    caliperWidth.DisplayName = "投影宽度 (Projection Width px)";
    caliperWidth.Tooltip = "单个卡尺沿切线方向的灰度平均投影带宽，用于抗噪平滑";
    caliperWidth.Type = ParamType::IntSlider;
    caliperWidth.Value = 12;
    caliperWidth.MinValue = 3;
    caliperWidth.MaxValue = 80;
    caliperWidth.Step = 1;
    _params.push_back(caliperWidth);

    OpParameter polarity;
    polarity.Name = "polarity";
    polarity.DisplayName = "跃迁极性 (Edge Polarity)";
    polarity.Tooltip = "限定卡尺沿搜索箭头扫描到的灰度跃迁极性方向 (默认任意极性可同时匹配暗->亮与亮->暗)";
    polarity.Type = ParamType::ComboBox;
    polarity.EnumOptions = {
        "暗到亮 (Dark -> Light)",
        "亮到暗 (Light -> Dark)",
        "任意极性 (Any Polarity)"
    };
    polarity.Value = 2;
    _params.push_back(polarity);

    OpParameter edgeMode;
    edgeMode.Name = "edgeSelectMode";
    edgeMode.DisplayName = "边缘选择策略 (Edge Mode)";
    edgeMode.Tooltip = "当卡尺内存在多处跃迁边缘时的优选策略";
    edgeMode.Type = ParamType::ComboBox;
    edgeMode.EnumOptions = {
        "最强对比度 (Best Contrast)",
        "第一个跃迁 (First Edge)",
        "最后一个跃迁 (Last Edge)"
    };
    edgeMode.Value = 0;
    _params.push_back(edgeMode);

    OpParameter contrast;
    contrast.Name = "contrastThreshold";
    contrast.DisplayName = "对比度阈值 (Contrast Threshold)";
    contrast.Tooltip = "一维梯度幅值大于该门限才判定为有效灰度跃迁点";
    contrast.Type = ParamType::DoubleSlider;
    contrast.Value = 10.0;
    contrast.MinValue = 1.0;
    contrast.MaxValue = 120.0;
    contrast.Step = 1.0;
    _params.push_back(contrast);

    OpParameter filterHalf;
    filterHalf.Name = "filterHalfSize";
    filterHalf.DisplayName = "滤波半宽 (Filter Half Size px)";
    filterHalf.Tooltip = "一维梯度差分平滑半宽 (等价于 CogFindLineTool FilterHalfSizeInPixels)";
    filterHalf.Type = ParamType::IntSlider;
    filterHalf.Value = 2;
    filterHalf.MinValue = 1;
    filterHalf.MaxValue = 8;
    filterHalf.Step = 1;
    _params.push_back(filterHalf);

    OpParameter outlierCount;
    outlierCount.Name = "outlierIgnoreCount";
    outlierCount.DisplayName = "忽略离群点数 (Num To Ignore)";
    outlierCount.Tooltip = "迭代拟合时允许剔除的最大离群点数 (设为 0 表示保留全部跃迁点直接最小二乘拟合)";
    outlierCount.Type = ParamType::IntSlider;
    outlierCount.Value = 3;
    outlierCount.MinValue = 0;
    outlierCount.MaxValue = 50;
    outlierCount.Step = 1;
    _params.push_back(outlierCount);

    OpParameter outlierDist;
    outlierDist.Name = "outlierDistancePx";
    outlierDist.DisplayName = "离群距离阈值 (Outlier Threshold px)";
    outlierDist.Tooltip = "边缘点到拟合直线的垂直距离超过该阈值即被判定为离群点并参与忽略计数";
    outlierDist.Type = ParamType::DoubleSlider;
    outlierDist.Value = 3.0;
    outlierDist.MinValue = 0.5;
    outlierDist.MaxValue = 50.0;
    outlierDist.Step = 0.5;
    _params.push_back(outlierDist);

    OpParameter minAngle;
    minAngle.Name = "minLineAngleDeg";
    minAngle.DisplayName = "合格最小角度 (Min Angle °)";
    minAngle.Tooltip = "拟合直线倾角合格范围下限 (-90° ~ +90° 标准化直线角，默认不限制)";
    minAngle.Type = ParamType::DoubleSlider;
    minAngle.Value = -180.0;
    minAngle.MinValue = -180.0;
    minAngle.MaxValue = 180.0;
    minAngle.Step = 1.0;
    _params.push_back(minAngle);

    OpParameter maxAngle;
    maxAngle.Name = "maxLineAngleDeg";
    maxAngle.DisplayName = "合格最大角度 (Max Angle °)";
    maxAngle.Tooltip = "拟合直线倾角合格范围上限 (-90° ~ +90° 标准化直线角，默认不限制)";
    maxAngle.Type = ParamType::DoubleSlider;
    maxAngle.Value = 180.0;
    maxAngle.MinValue = -180.0;
    maxAngle.MaxValue = 180.0;
    maxAngle.Step = 1.0;
    _params.push_back(maxAngle);

    OpParameter enableVerdict;
    enableVerdict.Name = "enableVerdict";
    enableVerdict.DisplayName = "启用 OK/NG 判定";
    enableVerdict.Tooltip = "开启后要求成功拟合直线且角度处于公差区间内";
    enableVerdict.Type = ParamType::CheckBox;
    enableVerdict.Value = true;
    _params.push_back(enableVerdict);
}

std::string FindLineCaliperFlowNode::GetPrincipleDoc() const
{
    return "### 📐 找线卡尺工具 (CogFindLineTool 模型)\n\n"
           "**【核心工作流程】**\n"
           "1. **卡尺阵列排布**：沿检测区域切线方向均匀放置 `numCalipers` 个投影卡尺，支持通过 **搜索角度** 或拖拽 **旋转矩形 ROI** 对准任意倾斜边缘，并兼容位置修正（FixturePose）。\n"
           "2. **1D 投影与灰度跃迁提取**：对每个卡尺框内灰度沿投影宽度求均值，再用对称梯度核（半宽 `filterHalfSize`）提取满足极性与对比度门限的跃迁峰值，并用二次抛物线插值得到亚像素边缘点。\n"
           "3. **离群点剔除与最小二乘精修**：先通过确定性点对共识锁定主导直线，随后迭代剔除距离超过 `outlierDistancePx` 且在 `outlierIgnoreCount`（NumToIgnore）限额内的最差离群点（红色 × 标记），最后对全部有效内点（绿色 + 标记）执行正交全最小二乘拟合（支持任意垂直/倾斜角度，无斜率无穷大问题）。";
}

std::vector<PortDescriptor> FindLineCaliperFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, false }
    };
}

std::vector<PortDescriptor> FindLineCaliperFlowNode::GetOutputPorts() const
{
    return {
        { "out", "找线标注图", PortDataType::Image, true },
        { "angle", "拟合直线角度 (°)", PortDataType::Numeric, false },
        { "inlierCount", "有效内点数", PortDataType::Numeric, false },
        { "passed", "找线是否合格", PortDataType::Bool, false },
        { "measurements", "找线测量明细", PortDataType::Measurements, false },
        { "detections", "结构化测量载体", PortDataType::Detections, false }
    };
}

bool FindLineCaliperFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    cv::Mat inImg = input.GetImageOrFallback("in", true);
    if (inImg.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    const FlowPortPacket* fixPkt = input.FindPort("fixture");
    FixturePose pose;
    const FixturePose* posePtr = nullptr;
    if (fixPkt != nullptr && fixPkt->Type == PortDataType::FixturePose)
    {
        pose = fixPkt->GetFixture();
        if (pose.Valid)
        {
            posePtr = &pose;
        }
    }

    const cv::Mat gray = PrepareGray8U(inImg);

    // 解析测量 ROI 与屏蔽 ROI（若开启位置修正跟随，TransformRoi 自动完成平移/旋转/缩放）
    RoiRegion measRoi;
    bool hasRoi = false;
    cv::Mat excludeMask = cv::Mat::zeros(gray.size(), CV_8UC1);
    bool hasExclude = false;

    for (const auto& roi : _rois)
    {
        if (!roi.Enabled)
        {
            continue;
        }
        if (!hasRoi && (roi.Role == RoiRole::Measurement || roi.Role == RoiRole::Inspection || roi.Role == RoiRole::Locating))
        {
            measRoi = (posePtr != nullptr) ? FixtureTransformUtils::TransformRoi(roi, *posePtr) : roi;
            hasRoi = true;
        }
        else if (roi.Role == RoiRole::ExcludeMask)
        {
            RoiRegion activeEx = (posePtr != nullptr) ? FixtureTransformUtils::TransformRoi(roi, *posePtr) : roi;
            cv::Mat exMask = FixtureTransformUtils::RasterizeRoiMask(activeEx, gray.size());
            if (!exMask.empty())
            {
                cv::bitwise_or(excludeMask, exMask, excludeMask);
                hasExclude = true;
            }
        }
    }
    if (!hasExclude)
    {
        excludeMask = cv::Mat();
    }

    const int numCalipers = std::clamp(GetParamInt("numCalipers", 15), 3, 60);
    const double searchAngleOffsetDeg = GetParamDouble("searchAngleDeg", 0.0);
    const int searchLenParam = std::max(0, GetParamInt("searchLength", 0));
    const int projWidth = std::clamp(GetParamInt("caliperWidth", 12), 3, 80);
    const int polarity = GetParamInt("polarity", 2);
    const int edgeMode = GetParamInt("edgeSelectMode", 0);
    const double contrastThresh = std::max(1.0, GetParamDouble("contrastThreshold", 10.0));
    const int halfSize = std::clamp(GetParamInt("filterHalfSize", 2), 1, 8);
    const int maxIgnore = std::max(0, GetParamInt("outlierIgnoreCount", 3));
    const double outlierDistPx = std::max(0.5, GetParamDouble("outlierDistancePx", 3.0));
    const double minAngleDeg = GetParamDouble("minLineAngleDeg", -180.0);
    const double maxAngleDeg = std::max(minAngleDeg, GetParamDouble("maxLineAngleDeg", 180.0));

    // 计算卡尺阵列中心、有效搜索角度、搜索长度和沿线跨度
    cv::Point2d regionCenter(gray.cols * 0.5, gray.rows * 0.5);
    double effectiveSearchAngleDeg = searchAngleOffsetDeg;
    double effectiveSearchLen = 0.0;
    double effectiveSpanLen = 0.0;

    if (hasRoi)
    {
        regionCenter = measRoi.Center;
        double roiBaseW = std::max(10.0, measRoi.Width);
        double roiBaseH = std::max(10.0, measRoi.Height);
        if (measRoi.Shape == RoiShapeType::Circle || measRoi.Shape == RoiShapeType::Ring)
        {
            roiBaseW = std::max(10.0, measRoi.OuterRadius * 2.0);
            roiBaseH = roiBaseW;
        }
        else if (measRoi.Shape == RoiShapeType::Polygon && !measRoi.PolygonPoints.empty())
        {
            cv::Rect b = FixtureTransformUtils::ComputeBoundingRect(measRoi, gray.size());
            roiBaseW = std::max(10.0, static_cast<double>(b.width));
            roiBaseH = std::max(10.0, static_cast<double>(b.height));
        }

        const double relRad = searchAngleOffsetDeg * kFindLinePi / 180.0;
        const double absCos = std::abs(std::cos(relRad));
        const double absSin = std::abs(std::sin(relRad));
        effectiveSearchAngleDeg = measRoi.AngleDeg + searchAngleOffsetDeg;
        effectiveSpanLen = std::max(16.0, roiBaseW * absSin + roiBaseH * absCos);
        effectiveSearchLen = (searchLenParam > 0)
            ? static_cast<double>(searchLenParam)
            : std::max(16.0, roiBaseW * absCos + roiBaseH * absSin);
    }
    else
    {
        if (posePtr != nullptr && posePtr->Valid && posePtr->HasReference)
        {
            regionCenter = FixtureTransformUtils::ApplyAffinePoint(regionCenter, FixtureTransformUtils::ComputeAffine(*posePtr));
            effectiveSearchAngleDeg += (posePtr->AngleDeg - posePtr->RefAngleDeg);
        }
        const double baseMin = static_cast<double>(std::min(gray.cols, gray.rows));
        effectiveSpanLen = std::max(24.0, baseMin * 0.65);
        effectiveSearchLen = (searchLenParam > 0)
            ? static_cast<double>(searchLenParam)
            : std::max(24.0, baseMin * 0.55);
    }

    const int searchSteps = std::max(halfSize * 2 + 5, static_cast<int>(std::round(effectiveSearchLen)));
    const double rad = effectiveSearchAngleDeg * kFindLinePi / 180.0;
    const cv::Point2d uSearch(std::cos(rad), std::sin(rad));
    const cv::Point2d uTangent(-uSearch.y, uSearch.x);

    // 在每个卡尺窗口采集 1D 投影并提取亚像素灰度跃迁点
    std::vector<CaliperSampleCandidate> calipers;
    calipers.reserve(static_cast<size_t>(numCalipers));

    const double margin = std::min(static_cast<double>(projWidth) * 0.45, effectiveSpanLen * 0.15);
    const double usableSpan = std::max(2.0, effectiveSpanLen - margin * 2.0);
    const double searchHalfSpan = 0.5 * static_cast<double>(searchSteps - 1);
    const double widthHalfSpan = 0.5 * static_cast<double>(projWidth - 1);

    std::vector<cv::Point2d> candidatePts;
    std::vector<int> candidateToCaliperIdx;

    for (int k = 0; k < numCalipers; ++k)
    {
        const double ratio = (numCalipers > 1) ? (static_cast<double>(k) / static_cast<double>(numCalipers - 1) - 0.5) : 0.0;
        const cv::Point2d cCenter = regionCenter + uTangent * (ratio * usableSpan);

        CaliperSampleCandidate item;
        item.CaliperIndex = k;
        item.Center = cCenter;

        std::vector<double> profile(static_cast<size_t>(searchSteps), 0.0);
        std::vector<bool> validSample(static_cast<size_t>(searchSteps), false);

        for (int s = 0; s < searchSteps; ++s)
        {
            const double ds = static_cast<double>(s) - searchHalfSpan;
            double accum = 0.0;
            int cnt = 0;
            for (int w = 0; w < projWidth; ++w)
            {
                const double dw = static_cast<double>(w) - widthHalfSpan;
                const double px = cCenter.x + uSearch.x * ds + uTangent.x * dw;
                const double py = cCenter.y + uSearch.y * ds + uTangent.y * dw;
                double val = 0.0;
                if (SampleGrayBilinear(gray, excludeMask, px, py, val))
                {
                    accum += val;
                    ++cnt;
                }
            }
            if (cnt > 0)
            {
                profile[static_cast<size_t>(s)] = accum / static_cast<double>(cnt);
                validSample[static_cast<size_t>(s)] = true;
            }
        }

        std::vector<double> resp(static_cast<size_t>(searchSteps), 0.0);
        std::vector<bool> validGrad(static_cast<size_t>(searchSteps), false);

        for (int s = halfSize; s + halfSize < searchSteps; ++s)
        {
            bool ok = true;
            double diffSum = 0.0;
            for (int d = 1; d <= halfSize; ++d)
            {
                if (!validSample[static_cast<size_t>(s - d)] || !validSample[static_cast<size_t>(s + d)])
                {
                    ok = false;
                    break;
                }
                diffSum += (profile[static_cast<size_t>(s + d)] - profile[static_cast<size_t>(s - d)]);
            }
            if (!ok)
            {
                continue;
            }

            const double g = diffSum / static_cast<double>(halfSize);
            double score = 0.0;
            if (polarity == 0)
            {
                score = g;
            }
            else if (polarity == 1)
            {
                score = -g;
            }
            else
            {
                score = std::abs(g);
            }
            resp[static_cast<size_t>(s)] = score;
            validGrad[static_cast<size_t>(s)] = true;
        }

        int chosenS = -1;
        double chosenScore = -1.0;

        for (int s = halfSize + 1; s + halfSize + 1 < searchSteps; ++s)
        {
            if (!validGrad[static_cast<size_t>(s - 1)] ||
                !validGrad[static_cast<size_t>(s)] ||
                !validGrad[static_cast<size_t>(s + 1)])
            {
                continue;
            }

            const double rPrev = resp[static_cast<size_t>(s - 1)];
            const double rCur = resp[static_cast<size_t>(s)];
            const double rNext = resp[static_cast<size_t>(s + 1)];

            if (rCur < contrastThresh)
            {
                continue;
            }
            const bool isLocalPeak = (rCur >= rPrev && rCur > rNext) || (rCur > rPrev && rCur >= rNext);
            if (!isLocalPeak)
            {
                continue;
            }

            if (edgeMode == 0) // 最强对比度
            {
                if (rCur > chosenScore)
                {
                    chosenScore = rCur;
                    chosenS = s;
                }
            }
            else if (edgeMode == 1) // 第一个边缘
            {
                chosenScore = rCur;
                chosenS = s;
                break;
            }
            else // 最后一个边缘
            {
                chosenScore = rCur;
                chosenS = s;
            }
        }

        if (chosenS >= 0)
        {
            const double y1 = resp[static_cast<size_t>(chosenS - 1)];
            const double y2 = resp[static_cast<size_t>(chosenS)];
            const double y3 = resp[static_cast<size_t>(chosenS + 1)];
            const double denom = 2.0 * (y1 - 2.0 * y2 + y3);
            double subOffset = 0.0;
            if (std::abs(denom) > 1e-6)
            {
                subOffset = std::clamp((y1 - y3) / denom, -0.5, 0.5);
            }
            const double sSub = static_cast<double>(chosenS) + subOffset;
            item.Found = true;
            item.Contrast = chosenScore;
            item.EdgePoint = cCenter + uSearch * (sSub - searchHalfSpan);

            candidateToCaliperIdx.push_back(static_cast<int>(calipers.size()));
            candidatePts.push_back(item.EdgePoint);
        }

        calipers.push_back(item);
    }

    // 离群点剔除 + 最小二乘直线拟合
    FittedLineModel fittedLine;
    int inlierCount = 0;
    int outlierCount = 0;
    double rmsError = 0.0;
    double fittedAngleDeg = 0.0;

    const int foundCount = static_cast<int>(candidatePts.size());
    if (foundCount >= 2)
    {
        std::vector<int> activeIndices(static_cast<size_t>(foundCount));
        for (int i = 0; i < foundCount; ++i)
        {
            activeIndices[static_cast<size_t>(i)] = i;
        }

        const int maxTrim = std::min(maxIgnore, foundCount - 2);
        FittedLineModel currentModel = (maxTrim > 0)
            ? FindConsensusLineHypothesis(candidatePts, outlierDistPx)
            : FitOrthogonalLeastSquares(candidatePts);

        for (int trimStep = 0; trimStep < maxTrim && activeIndices.size() > 2; ++trimStep)
        {
            double maxDist = -1.0;
            size_t worstPos = 0;
            for (size_t pos = 0; pos < activeIndices.size(); ++pos)
            {
                const int idx = activeIndices[pos];
                const double d = PointToLinePerpDistance(candidatePts[static_cast<size_t>(idx)], currentModel);
                if (d > maxDist)
                {
                    maxDist = d;
                    worstPos = pos;
                }
            }

            if (maxDist <= outlierDistPx)
            {
                break;
            }

            const int rejectedCandIdx = activeIndices[worstPos];
            const int calIdx = candidateToCaliperIdx[static_cast<size_t>(rejectedCandIdx)];
            calipers[static_cast<size_t>(calIdx)].IsOutlier = true;

            activeIndices.erase(activeIndices.begin() + static_cast<long>(worstPos));

            std::vector<cv::Point2d> inlierPts;
            inlierPts.reserve(activeIndices.size());
            for (int idx : activeIndices)
            {
                inlierPts.push_back(candidatePts[static_cast<size_t>(idx)]);
            }
            currentModel = FitOrthogonalLeastSquares(inlierPts);
        }

        std::vector<cv::Point2d> finalInliers;
        finalInliers.reserve(activeIndices.size());
        for (int idx : activeIndices)
        {
            finalInliers.push_back(candidatePts[static_cast<size_t>(idx)]);
        }

        fittedLine = FitOrthogonalLeastSquares(finalInliers);
        inlierCount = static_cast<int>(finalInliers.size());
        outlierCount = foundCount - inlierCount;

        if (fittedLine.Valid)
        {
            double sqSum = 0.0;
            for (const auto& pt : finalInliers)
            {
                const double d = PointToLinePerpDistance(pt, fittedLine);
                sqSum += d * d;
            }
            rmsError = std::sqrt(sqSum / static_cast<double>(std::max(1, inlierCount)));
            fittedAngleDeg = std::atan2(fittedLine.Direction.y, fittedLine.Direction.x) * 180.0 / kFindLinePi;
        }
    }

    const bool anglePassed = (fittedAngleDeg >= minAngleDeg && fittedAngleDeg <= maxAngleDeg);
    const bool lineFound = fittedLine.Valid && inlierCount >= 2;
    const bool passed = lineFound && anglePassed;

    // 渲染高精度工业视觉找线可视化画布
    cv::Mat canvas = EnsureBgr(inImg);
    if (hasRoi)
    {
        FixtureTransformUtils::DrawRoiOverlay(canvas, measRoi, nullptr);
    }

    // 绘制每个卡尺框、搜索方向箭头及跃迁点 (绿=内点, 红×=离群点)
    for (const auto& cal : calipers)
    {
        const cv::Point2d halfS = uSearch * searchHalfSpan;
        const cv::Point2d halfW = uTangent * std::max(1.5, widthHalfSpan * 0.45);
        const cv::Point2d corners[4] = {
            cal.Center - halfS - halfW,
            cal.Center + halfS - halfW,
            cal.Center + halfS + halfW,
            cal.Center - halfS + halfW
        };
        const cv::Scalar boxColor(210, 180, 60);
        for (int e = 0; e < 4; ++e)
        {
            cv::line(canvas, corners[e], corners[(e + 1) % 4], boxColor, 1, cv::LINE_AA);
        }

        // 在中心卡尺及两端绘制搜索方向箭头，方便调节角度时直观辨认方向
        if (cal.CaliperIndex == 0 || cal.CaliperIndex == numCalipers / 2 || cal.CaliperIndex == numCalipers - 1)
        {
            const cv::Point2d arrowStart = cal.Center - uSearch * std::min(searchHalfSpan, 14.0);
            const cv::Point2d arrowEnd = cal.Center + uSearch * std::min(searchHalfSpan, 18.0);
            cv::arrowedLine(canvas, arrowStart, arrowEnd, cv::Scalar(0, 215, 255), 1, cv::LINE_AA, 0, 0.35);
        }

        if (cal.Found)
        {
            if (cal.IsOutlier)
            {
                cv::drawMarker(canvas, cal.EdgePoint, cv::Scalar(0, 60, 255), cv::MARKER_TILTED_CROSS, 11, 2, cv::LINE_AA);
            }
            else
            {
                cv::drawMarker(canvas, cal.EdgePoint, cv::Scalar(0, 240, 90), cv::MARKER_CROSS, 10, 2, cv::LINE_AA);
            }
        }
    }

    if (lineFound)
    {
        const cv::Scalar fitColor = passed ? cv::Scalar(0, 255, 110) : cv::Scalar(0, 120, 255);
        const double lineExtend = std::max(effectiveSpanLen * 0.65, static_cast<double>(std::max(canvas.cols, canvas.rows)) * 0.35);
        cv::Point p1(
            cvRound(fittedLine.Origin.x - fittedLine.Direction.x * lineExtend),
            cvRound(fittedLine.Origin.y - fittedLine.Direction.y * lineExtend));
        cv::Point p2(
            cvRound(fittedLine.Origin.x + fittedLine.Direction.x * lineExtend),
            cvRound(fittedLine.Origin.y + fittedLine.Direction.y * lineExtend));
        if (cv::clipLine(cv::Size(canvas.cols, canvas.rows), p1, p2))
        {
            cv::line(canvas, p1, p2, cv::Scalar(0, 0, 0), 4, cv::LINE_AA);
            cv::line(canvas, p1, p2, fitColor, 2, cv::LINE_AA);
        }
    }

    // 顶部角标信息汇总
    {
        std::ostringstream hud;
        hud << std::fixed << std::setprecision(2)
            << "FindLine: " << inlierCount << "/" << foundCount
            << " Out:" << outlierCount
            << " Ang:" << fittedAngleDeg << " deg"
            << " RMS:" << rmsError << " px";
        cv::putText(canvas, hud.str(), cv::Point(12, 26), cv::FONT_HERSHEY_SIMPLEX, 0.55, cv::Scalar(0, 0, 0), 3, cv::LINE_AA);
        cv::putText(canvas, hud.str(), cv::Point(12, 26), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                    passed ? cv::Scalar(0, 255, 120) : cv::Scalar(0, 140, 255), 1, cv::LINE_AA);
    }

    FlowInspectionPayload payload;
    payload.Measurements["findline.found"] = lineFound;
    payload.Measurements["findline.angle"] = fittedAngleDeg;
    payload.Measurements["findline.inlierCount"] = static_cast<double>(inlierCount);
    payload.Measurements["findline.outlierCount"] = static_cast<double>(outlierCount);
    payload.Measurements["findline.foundCount"] = static_cast<double>(foundCount);
    payload.Measurements["findline.rmsError"] = rmsError;
    payload.Measurements["findline.centerX"] = fittedLine.Origin.x;
    payload.Measurements["findline.centerY"] = fittedLine.Origin.y;
    payload.Measurements["findline.vx"] = fittedLine.Direction.x;
    payload.Measurements["findline.vy"] = fittedLine.Direction.y;
    payload.Measurements["findline.passed"] = passed;

    AddResult("findline.found", "是否找到直线", lineFound);
    AddResult("findline.angle", "直线倾角", fittedAngleDeg, "deg");
    AddResult("findline.inlierCount", "有效内点数", static_cast<std::int64_t>(inlierCount));
    AddResult("findline.outlierCount", "剔除离群点数", static_cast<std::int64_t>(outlierCount));
    AddResult("findline.foundCount", "卡尺检出点数", static_cast<std::int64_t>(foundCount));
    AddResult("findline.rmsError", "拟合均方根误差", rmsError, "px");
    AddResult("findline.centerX", "直线参考中心 X", fittedLine.Origin.x, "px");
    AddResult("findline.centerY", "直线参考中心 Y", fittedLine.Origin.y, "px");
    AddResult("findline.passed", "找线判定合格", passed);

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("angle", FlowPortPacket::FromNumeric(fittedAngleDeg));
    output.SetPort("inlierCount", FlowPortPacket::FromNumeric(static_cast<double>(inlierCount)));
    output.SetPort("passed", FlowPortPacket::FromBool(passed));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(payload.Measurements));
    output.SetPort("detections", FlowPortPacket::FromInspection(payload));
    output.PreviewImage = canvas;
    output.InspectionPayload = payload;
    output.StructuredResults = _results;

    if (GetParamBool("enableVerdict", true))
    {
        output.Verdict = passed ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
        std::ostringstream reason;
        reason << std::fixed << std::setprecision(2);
        if (!lineFound)
        {
            reason << "找线失败: 检出有效边缘点不足 (" << foundCount << "/" << numCalipers << ")";
        }
        else if (!anglePassed)
        {
            reason << "直线角度超差: 实测 " << fittedAngleDeg << "°, 允许 ["
                   << minAngleDeg << "°, " << maxAngleDeg << "°]";
        }
        else
        {
            reason << "找线合格: 角度 " << fittedAngleDeg << "°, 内点 " << inlierCount
                   << "/" << foundCount << ", 离群 " << outlierCount << ", RMS=" << rmsError << "px";
        }
        output.VerdictReason = reason.str();
    }

    errorMsg.clear();
    return true;
}

std::string FindLineCaliperFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "findLineOut");
    const int numCalipers = std::clamp(GetParamInt("numCalipers", 15), 3, 60);
    const double angleDeg = GetParamDouble("searchAngleDeg", 0.0);
    const int searchLen = std::max(0, GetParamInt("searchLength", 0));
    const int projWidth = std::clamp(GetParamInt("caliperWidth", 12), 3, 80);
    const int polarity = GetParamInt("polarity", 2);
    const double contrastThresh = std::max(1.0, GetParamDouble("contrastThreshold", 10.0));
    const int halfSize = std::clamp(GetParamInt("filterHalfSize", 2), 1, 8);
    const int maxIgnore = std::max(0, GetParamInt("outlierIgnoreCount", 3));
    const double outlierDistPx = std::max(0.5, GetParamDouble("outlierDistancePx", 3.0));

    std::ostringstream ss;
    ss << "// CogFindLineTool 风格多卡尺找线与离群点剔除最小二乘拟合\n"
       << "cv::Mat flGray_" << outVar << ";\n"
       << "if (" << inVar << ".channels() == 4) { cv::cvtColor(" << inVar << ", flGray_" << outVar << ", cv::COLOR_BGRA2GRAY); cv::cvtColor(" << inVar << ", " << outVar << ", cv::COLOR_BGRA2BGR); }\n"
       << "else if (" << inVar << ".channels() == 3) { cv::cvtColor(" << inVar << ", flGray_" << outVar << ", cv::COLOR_BGR2GRAY); " << outVar << " = " << inVar << ".clone(); }\n"
       << "else { flGray_" << outVar << " = " << inVar << "; cv::cvtColor(" << inVar << ", " << outVar << ", cv::COLOR_GRAY2BGR); }\n"
       << "const int numCalipers = " << numCalipers << ", projWidth = " << projWidth << ", halfSize = " << halfSize << ";\n"
       << "const double searchAngleRad = " << angleDeg << " * CV_PI / 180.0;\n"
       << "const cv::Point2d uSearch(std::cos(searchAngleRad), std::sin(searchAngleRad));\n"
       << "const cv::Point2d uTan(-uSearch.y, uSearch.x);\n"
       << "const cv::Point2d center(flGray_" << outVar << ".cols * 0.5, flGray_" << outVar << ".rows * 0.5);\n"
       << "const double baseMin = std::min(flGray_" << outVar << ".cols, flGray_" << outVar << ".rows);\n"
       << "const double spanLen = std::max(24.0, baseMin * 0.65);\n"
       << "const int searchSteps = " << (searchLen > 0 ? std::to_string(searchLen) : "static_cast<int>(std::max(24.0, baseMin * 0.55))") << ";\n"
       << "std::vector<cv::Point2f> foundEdges;\n"
       << "for (int k = 0; k < numCalipers; ++k) {\n"
       << "    double ratio = (numCalipers > 1) ? (double(k) / (numCalipers - 1) - 0.5) : 0.0;\n"
       << "    cv::Point2d c = center + uTan * (ratio * spanLen);\n"
       << "    std::vector<double> prof(searchSteps, 0.0);\n"
       << "    for (int s = 0; s < searchSteps; ++s) {\n"
       << "        double ds = s - 0.5 * (searchSteps - 1), sum = 0.0; int cnt = 0;\n"
       << "        for (int w = 0; w < projWidth; ++w) {\n"
       << "            double dw = w - 0.5 * (projWidth - 1);\n"
       << "            int px = cvRound(c.x + uSearch.x * ds + uTan.x * dw), py = cvRound(c.y + uSearch.y * ds + uTan.y * dw);\n"
       << "            if (px >= 0 && px < flGray_" << outVar << ".cols && py >= 0 && py < flGray_" << outVar << ".rows) { sum += flGray_" << outVar << ".at<uchar>(py, px); ++cnt; }\n"
       << "        }\n"
       << "        if (cnt > 0) prof[s] = sum / cnt;\n"
       << "    }\n"
       << "    int bestS = -1; double bestScore = " << contrastThresh << ";\n"
       << "    for (int s = halfSize; s + halfSize < searchSteps; ++s) {\n"
       << "        double g = 0.0; for (int d = 1; d <= halfSize; ++d) g += (prof[s + d] - prof[s - d]); g /= halfSize;\n"
       << "        double sc = (" << polarity << " == 0) ? g : ((" << polarity << " == 1) ? -g : std::abs(g));\n"
       << "        if (sc >= bestScore) { bestScore = sc; bestS = s; }\n"
       << "    }\n"
       << "    if (bestS >= 0) foundEdges.emplace_back(float(c.x + uSearch.x * (bestS - 0.5 * (searchSteps - 1))), float(c.y + uSearch.y * (bestS - 0.5 * (searchSteps - 1))));\n"
       << "}\n"
       << "// 忽略最多 " << maxIgnore << " 个超距(>" << outlierDistPx << "px)离群点后最小二乘拟合\n"
       << "if (foundEdges.size() >= 2) {\n"
       << "    std::vector<cv::Point2f> inliers = foundEdges;\n"
       << "    cv::Vec4f line;\n"
       << "    const int maxTrim = std::min(" << maxIgnore << ", static_cast<int>(inliers.size()) - 2);\n"
       << "    for (int step = 0; step < maxTrim && inliers.size() > 2; ++step) {\n"
       << "        cv::fitLine(inliers, line, cv::DIST_L2, 0, 0.01, 0.01);\n"
       << "        double maxD = -1.0; size_t worstIdx = 0;\n"
       << "        for (size_t i = 0; i < inliers.size(); ++i) {\n"
       << "            double d = std::abs(line[0] * (inliers[i].y - line[3]) - line[1] * (inliers[i].x - line[2]));\n"
       << "            if (d > maxD) { maxD = d; worstIdx = i; }\n"
       << "        }\n"
       << "        if (maxD <= " << outlierDistPx << ") { break; }\n"
       << "        inliers.erase(inliers.begin() + static_cast<long>(worstIdx));\n"
       << "    }\n"
       << "    cv::fitLine(inliers, line, cv::DIST_L2, 0, 0.01, 0.01);\n"
       << "    double span = std::max(" << outVar << ".cols, " << outVar << ".rows) * 1.5;\n"
       << "    cv::Point p1(cvRound(line[2] - line[0] * span), cvRound(line[3] - line[1] * span));\n"
       << "    cv::Point p2(cvRound(line[2] + line[0] * span), cvRound(line[3] + line[1] * span));\n"
       << "    if (cv::clipLine(" << outVar << ".size(), p1, p2)) cv::line(" << outVar << ", p1, p2, cv::Scalar(0, 255, 110), 2, cv::LINE_AA);\n"
       << "}";
    return ss.str();
}

std::string FindLineCaliperFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "find_line_out");
    const int numCalipers = std::clamp(GetParamInt("numCalipers", 15), 3, 60);
    const double angleDeg = GetParamDouble("searchAngleDeg", 0.0);
    const int searchLen = std::max(0, GetParamInt("searchLength", 0));
    const int projWidth = std::clamp(GetParamInt("caliperWidth", 12), 3, 80);
    const int polarity = GetParamInt("polarity", 2);
    const double contrastThresh = std::max(1.0, GetParamDouble("contrastThreshold", 10.0));
    const int halfSize = std::clamp(GetParamInt("filterHalfSize", 2), 1, 8);
    const int maxIgnore = std::max(0, GetParamInt("outlierIgnoreCount", 3));
    const double outlierDistPx = std::max(0.5, GetParamDouble("outlierDistancePx", 3.0));

    std::ostringstream ss;
    ss << "# CogFindLineTool 风格多卡尺找线与离群点剔除最小二乘拟合\n"
       << "if len(" << inVar << ".shape) == 3 and " << inVar << ".shape[2] == 4:\n"
       << "    _fl_gray = cv2.cvtColor(" << inVar << ", cv2.COLOR_BGRA2GRAY)\n"
       << "    " << outVar << " = cv2.cvtColor(" << inVar << ", cv2.COLOR_BGRA2BGR)\n"
       << "elif len(" << inVar << ".shape) == 3:\n"
       << "    _fl_gray = cv2.cvtColor(" << inVar << ", cv2.COLOR_BGR2GRAY)\n"
       << "    " << outVar << " = " << inVar << ".copy()\n"
       << "else:\n"
       << "    _fl_gray = " << inVar << "\n"
       << "    " << outVar << " = cv2.cvtColor(" << inVar << ", cv2.COLOR_GRAY2BGR)\n"
       << "_h, _w = _fl_gray.shape[:2]\n"
       << "_ang = np.deg2rad(" << angleDeg << ")\n"
       << "_u_s = np.array([np.cos(_ang), np.sin(_ang)])\n"
       << "_u_t = np.array([-_u_s[1], _u_s[0]])\n"
       << "_center = np.array([_w * 0.5, _h * 0.5])\n"
       << "_span = max(24.0, min(_w, _h) * 0.65)\n"
       << "_steps = " << (searchLen > 0 ? std::to_string(searchLen) : "int(max(24.0, min(_w, _h) * 0.55))") << "\n"
       << "_edges = []\n"
       << "for _k in range(" << numCalipers << "):\n"
       << "    _ratio = (_k / max(1, " << numCalipers << " - 1) - 0.5) if " << numCalipers << " > 1 else 0.0\n"
       << "    _c = _center + _u_t * (_ratio * _span)\n"
       << "    _prof = np.zeros(_steps, dtype=np.float64)\n"
       << "    for _s in range(_steps):\n"
       << "        _ds = _s - 0.5 * (_steps - 1)\n"
       << "        _vals = []\n"
       << "        for _w_i in range(" << projWidth << "):\n"
       << "            _dw = _w_i - 0.5 * (" << projWidth << " - 1)\n"
       << "            _px = int(round(_c[0] + _u_s[0] * _ds + _u_t[0] * _dw))\n"
       << "            _py = int(round(_c[1] + _u_s[1] * _ds + _u_t[1] * _dw))\n"
       << "            if 0 <= _px < _w and 0 <= _py < _h:\n"
       << "                _vals.append(float(_fl_gray[_py, _px]))\n"
       << "        if _vals:\n"
       << "            _prof[_s] = np.mean(_vals)\n"
       << "    _best_s, _best_sc = -1, " << contrastThresh << "\n"
       << "    for _s in range(" << halfSize << ", _steps - " << halfSize << "):\n"
       << "        _g = sum(_prof[_s + _d] - _prof[_s - _d] for _d in range(1, " << halfSize << " + 1)) / " << halfSize << "\n"
       << "        _sc = _g if " << polarity << " == 0 else (-_g if " << polarity << " == 1 else abs(_g))\n"
       << "        if _sc >= _best_sc:\n"
       << "            _best_sc, _best_s = _sc, _s\n"
       << "    if _best_s >= 0:\n"
       << "        _edges.append(_c + _u_s * (_best_s - 0.5 * (_steps - 1)))\n"
       << "# 迭代忽略最多 " << maxIgnore << " 个离群点 (距离 > " << outlierDistPx << "px) 并执行最小二乘拟合\n"
       << "if len(_edges) >= 2:\n"
       << "    _pts = np.array(_edges, dtype=np.float32)\n"
       << "    for _ in range(min(" << maxIgnore << ", len(_pts) - 2)):\n"
       << "        _vx, _vy, _x0, _y0 = cv2.fitLine(_pts, cv2.DIST_L2, 0, 0.01, 0.01).flatten()\n"
       << "        _dists = np.abs(_vx * (_pts[:, 1] - _y0) - _vy * (_pts[:, 0] - _x0))\n"
       << "        _worst = int(np.argmax(_dists))\n"
       << "        if _dists[_worst] <= " << outlierDistPx << ":\n"
       << "            break\n"
       << "        _pts = np.delete(_pts, _worst, axis=0)\n"
       << "    _vx, _vy, _x0, _y0 = cv2.fitLine(_pts, cv2.DIST_L2, 0, 0.01, 0.01).flatten()\n"
       << "    _span_l = max(_w, _h) * 1.5\n"
       << "    _p1 = (int(round(float(_x0 - _vx * _span_l))), int(round(float(_y0 - _vy * _span_l))))\n"
       << "    _p2 = (int(round(float(_x0 + _vx * _span_l))), int(round(float(_y0 + _vy * _span_l))))\n"
       << "    _ok, _cp1, _cp2 = cv2.clipLine((0, 0, _w, _h), _p1, _p2)\n"
       << "    if _ok:\n"
       << "        cv2.line(" << outVar << ", _cp1, _cp2, (0, 255, 110), 2, cv2.LINE_AA)\n";
    return ss.str();
}
