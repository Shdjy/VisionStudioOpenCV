#include "VisionInspectionOps.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

// ============================================================================
// 1. BlobInspectionFlowNode
// ============================================================================

BlobInspectionFlowNode::BlobInspectionFlowNode()
{
    OpParameter threshMode;
    threshMode.Name = "threshMode";
    threshMode.DisplayName = "二值化方式";
    threshMode.Tooltip = "Otsu 自动大津法、手动固定阈值或自适应局部阈值";
    threshMode.Type = ParamType::ComboBox;
    threshMode.EnumOptions = { "Otsu 自动阈值", "Manual 手动阈值", "Adaptive 自适应阈值" };
    threshMode.Value = 0;
    _params.push_back(threshMode);

    OpParameter threshold;
    threshold.Name = "threshold";
    threshold.DisplayName = "手动阈值 (0~255)";
    threshold.Tooltip = "仅在 Manual 模式下生效";
    threshold.Type = ParamType::IntSlider;
    threshold.Value = 128;
    threshold.MinValue = 0;
    threshold.MaxValue = 255;
    threshold.Step = 1;
    _params.push_back(threshold);

    OpParameter polarity;
    polarity.Name = "polarity";
    polarity.DisplayName = "目标极性";
    polarity.Tooltip = "提取亮目标（白色前景）或暗目标（黑色前景）";
    polarity.Type = ParamType::ComboBox;
    polarity.EnumOptions = { "亮目标 (White)", "暗目标 (Black)" };
    polarity.Value = 0;
    _params.push_back(polarity);

    OpParameter minArea;
    minArea.Name = "minArea";
    minArea.DisplayName = "最小目标面积 (px²)";
    minArea.Tooltip = "过滤小于该面积的噪点";
    minArea.Type = ParamType::DoubleSlider;
    minArea.Value = 30.0;
    minArea.MinValue = 1.0;
    minArea.MaxValue = 500000.0;
    minArea.Step = 5.0;
    _params.push_back(minArea);

    OpParameter maxArea;
    maxArea.Name = "maxArea";
    maxArea.DisplayName = "最大目标面积 (px²)";
    maxArea.Tooltip = "过滤大于该面积的连通域";
    maxArea.Type = ParamType::DoubleSlider;
    maxArea.Value = 500000.0;
    maxArea.MinValue = 10.0;
    maxArea.MaxValue = 5000000.0;
    maxArea.Step = 50.0;
    _params.push_back(maxArea);

    OpParameter minCirc;
    minCirc.Name = "minCircularity";
    minCirc.DisplayName = "最小圆度 (0~1)";
    minCirc.Tooltip = "4π*Area/Perimeter²，设为 0 不限制";
    minCirc.Type = ParamType::DoubleSlider;
    minCirc.Value = 0.0;
    minCirc.MinValue = 0.0;
    minCirc.MaxValue = 1.0;
    minCirc.Step = 0.05;
    _params.push_back(minCirc);

    OpParameter minCnt;
    minCnt.Name = "expectedMinCount";
    minCnt.DisplayName = "合格最小数量";
    minCnt.Tooltip = "启用节点判定时，数量小于此值判 NG";
    minCnt.Type = ParamType::IntSlider;
    minCnt.Value = 1;
    minCnt.MinValue = 0;
    minCnt.MaxValue = 10000;
    minCnt.Step = 1;
    _params.push_back(minCnt);

    OpParameter maxCnt;
    maxCnt.Name = "expectedMaxCount";
    maxCnt.DisplayName = "合格最大数量";
    maxCnt.Tooltip = "启用节点判定时，数量大于此值判 NG";
    maxCnt.Type = ParamType::IntSlider;
    maxCnt.Value = 9999;
    maxCnt.MinValue = 0;
    maxCnt.MaxValue = 10000;
    maxCnt.Step = 1;
    _params.push_back(maxCnt);

    OpParameter enableVerdict;
    enableVerdict.Name = "enableVerdict";
    enableVerdict.DisplayName = "启用节点数量 OK/NG 判定";
    enableVerdict.Tooltip = "开启后根据 [合格最小数量, 合格最大数量] 自动给出节点 PASS/FAIL 状态";
    enableVerdict.Type = ParamType::CheckBox;
    enableVerdict.Value = true;
    _params.push_back(enableVerdict);
}

std::string BlobInspectionFlowNode::GetPrincipleDoc() const
{
    return "### 🔎 Blob 识别与计数 (Blob Inspection)\n\n"
           "1. 订阅定位节点的 `FixturePose` 对所有 **识别 ROI** 与 **屏蔽 ROI** 进行坐标修正。\n"
           "2. 仅在有效识别区域掩码内进行二值分割与连通域轮廓分析。\n"
           "3. 输出结构化目标集合 (`Detections`)、目标个数 (`Numeric`) 与节点合格状态 (`Bool`)。";
}

std::vector<PortDescriptor> BlobInspectionFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, false }
    };
}

std::vector<PortDescriptor> BlobInspectionFlowNode::GetOutputPorts() const
{
    return {
        { "out", "识别可视化图", PortDataType::Image, true },
        { "detections", "结构化目标集", PortDataType::Detections, false },
        { "count", "目标数量", PortDataType::Numeric, false },
        { "passed", "是否合格", PortDataType::Bool, false },
        { "measurements", "统计测量值", PortDataType::Measurements, false }
    };
}

bool BlobInspectionFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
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

    cv::Mat gray = EnsureGrayscale(inImg);
    cv::Mat blurGray;
    cv::GaussianBlur(gray, blurGray, cv::Size(3, 3), 0.8);

    RoiRole targetRole = RoiRole::Inspection;
    cv::Mat roiMask = FixtureTransformUtils::RasterizeCompositeMask(_rois, gray.size(), posePtr, &targetRole);

    int threshMode = GetParamInt("threshMode", 0);
    int manualThresh = GetParamInt("threshold", 128);
    int polarity = GetParamInt("polarity", 0);
    int threshFlag = (polarity == 0) ? cv::THRESH_BINARY : cv::THRESH_BINARY_INV;

    cv::Mat binary;
    if (threshMode == 0)
    {
        cv::threshold(blurGray, binary, 0, 255, threshFlag | cv::THRESH_OTSU);
    }
    else if (threshMode == 1)
    {
        cv::threshold(blurGray, binary, manualThresh, 255, threshFlag);
    }
    else
    {
        cv::adaptiveThreshold(blurGray, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C, threshFlag, 21, 5);
    }

    if (!roiMask.empty())
    {
        cv::bitwise_and(binary, roiMask, binary);
    }

    cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(binary, binary, cv::MORPH_OPEN, kernel);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(binary, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    double minArea = GetParamDouble("minArea", 30.0);
    double maxArea = GetParamDouble("maxArea", 500000.0);
    double minCirc = GetParamDouble("minCircularity", 0.0);

    FlowInspectionPayload payload;
    double totalArea = 0.0;
    cv::Mat canvas = EnsureBgr(inImg);

    for (const auto& roi : _rois)
    {
        if (roi.Enabled)
        {
            FixtureTransformUtils::DrawRoiOverlay(canvas, roi, posePtr);
        }
    }

    int idx = 0;
    for (const auto& c : contours)
    {
        double area = cv::contourArea(c);
        if (area < minArea || area > maxArea)
        {
            continue;
        }
        double peri = cv::arcLength(c, true);
        double circ = (peri > 1e-6) ? (4.0 * 3.14159265358979323846 * area / (peri * peri)) : 0.0;
        if (circ < minCirc)
        {
            continue;
        }

        cv::Rect box = cv::boundingRect(c);
        cv::Moments m = cv::moments(c);
        cv::Point2f center(
            m.m00 > 1e-6 ? static_cast<float>(m.m10 / m.m00) : box.x + box.width * 0.5f,
            m.m00 > 1e-6 ? static_cast<float>(m.m01 / m.m00) : box.y + box.height * 0.5f);

        FlowDetectedObject obj;
        obj.Rect = cv::Rect2f(static_cast<float>(box.x), static_cast<float>(box.y),
                              static_cast<float>(box.width), static_cast<float>(box.height));
        obj.ClassId = 0;
        obj.Confidence = 1.0f;
        obj.Label = "blob_" + std::to_string(++idx);
        obj.Center = center;
        obj.Area = area;
        obj.AspectRatio = box.height > 0 ? static_cast<double>(box.width) / box.height : 1.0;
        obj.Circularity = circ;
        payload.Objects.push_back(obj);
        totalArea += area;

        cv::rectangle(canvas, box, cv::Scalar(0, 230, 80), 2, cv::LINE_AA);
        cv::putText(canvas, "#" + std::to_string(idx), cv::Point(box.x, std::max(14, box.y - 4)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(0, 255, 160), 1, cv::LINE_AA);
    }

    int count = static_cast<int>(payload.Objects.size());
    int minExp = GetParamInt("expectedMinCount", 1);
    int maxExp = std::max(minExp, GetParamInt("expectedMaxCount", 9999));
    bool passed = (count >= minExp && count <= maxExp);

    payload.Statistics["blobCount"] = count;
    payload.Statistics["totalArea"] = totalArea;
    payload.Measurements["blob.count"] = count;
    payload.Measurements["blob.totalArea"] = totalArea;

    AddResult("blob.count", "检出目标数", static_cast<std::int64_t>(count), "个");
    AddResult("blob.totalArea", "目标总面积", totalArea, "px²");
    AddResult("blob.passed", "数量判定合格", passed);

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("detections", FlowPortPacket::FromInspection(payload));
    output.SetPort("count", FlowPortPacket::FromNumeric(static_cast<double>(count)));
    output.SetPort("passed", FlowPortPacket::FromBool(passed));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(payload.Measurements));
    output.PreviewImage = canvas;
    output.InspectionPayload = payload;
    output.StructuredResults = _results;

    if (GetParamBool("enableVerdict", true))
    {
        output.Verdict = passed ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
        output.VerdictReason = passed
            ? ("Blob 数量合格: " + std::to_string(count) + " 个")
            : ("Blob 数量超限: 实测 " + std::to_string(count) + " 个，要求 [" +
               std::to_string(minExp) + ", " + std::to_string(maxExp) + "]");
    }

    return true;
}

std::string BlobInspectionFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "blobOut");
    std::ostringstream oss;
    oss << "// Blob 识别与计数 (minArea=" << GetParamDouble("minArea", 30.0) << ")\n"
        << "cv::Mat " << outVar << " = " << inVar << ".clone();\n";
    return oss.str();
}

std::string BlobInspectionFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "blob_out");
    std::ostringstream oss;
    oss << "# Blob 识别与计数 (min_area=" << GetParamDouble("minArea", 30.0) << ")\n"
        << outVar << " = " << inVar << ".copy()\n";
    return oss.str();
}

// ============================================================================
// 2. SurfaceDefectFlowNode
// ============================================================================

SurfaceDefectFlowNode::SurfaceDefectFlowNode()
{
    OpParameter mode;
    mode.Name = "detectMode";
    mode.DisplayName = "缺陷检测模式";
    mode.Tooltip = "局部对比度残差无需示教图；示教基准图差分需先在标准良品图上点击示教";
    mode.Type = ParamType::ComboBox;
    mode.EnumOptions = { "局部对比度残差 (TopHat/BlackHat)", "示教基准图差分 (Golden Diff)" };
    mode.Value = 0;
    _params.push_back(mode);

    OpParameter diffThresh;
    diffThresh.Name = "diffThreshold";
    diffThresh.DisplayName = "异常灰度差阈值";
    diffThresh.Tooltip = "超过该残差或差分灰度的像素视为缺陷候选";
    diffThresh.Type = ParamType::IntSlider;
    diffThresh.Value = 25;
    diffThresh.MinValue = 3;
    diffThresh.MaxValue = 250;
    diffThresh.Step = 1;
    _params.push_back(diffThresh);

    OpParameter morphK;
    morphK.Name = "morphKernel";
    morphK.DisplayName = "局部滤波核尺寸";
    morphK.Tooltip = "用于局部对比度模式下抑制均匀背景照明变化";
    morphK.Type = ParamType::IntSlider;
    morphK.Value = 15;
    morphK.MinValue = 3;
    morphK.MaxValue = 65;
    morphK.Step = 2;
    _params.push_back(morphK);

    OpParameter minDefArea;
    minDefArea.Name = "minDefectArea";
    minDefArea.DisplayName = "最小缺陷面积 (px²)";
    minDefArea.Tooltip = "低于该面积的微小噪点将被忽略";
    minDefArea.Type = ParamType::DoubleSlider;
    minDefArea.Value = 15.0;
    minDefArea.MinValue = 1.0;
    minDefArea.MaxValue = 100000.0;
    minDefArea.Step = 1.0;
    _params.push_back(minDefArea);

    OpParameter maxAllowedDefects;
    maxAllowedDefects.Name = "maxAllowedDefects";
    maxAllowedDefects.DisplayName = "允许最大缺陷数";
    maxAllowedDefects.Tooltip = "超过此缺陷数量判定为 NG";
    maxAllowedDefects.Type = ParamType::IntSlider;
    maxAllowedDefects.Value = 0;
    maxAllowedDefects.MinValue = 0;
    maxAllowedDefects.MaxValue = 500;
    maxAllowedDefects.Step = 1;
    _params.push_back(maxAllowedDefects);

    OpParameter maxAllowedArea;
    maxAllowedArea.Name = "maxAllowedArea";
    maxAllowedArea.DisplayName = "单缺陷面积上限 (0=不限)";
    maxAllowedArea.Tooltip = "单个缺陷面积超过该阈值直接判定 NG，0 表示仅按缺陷数判定";
    maxAllowedArea.Type = ParamType::DoubleSlider;
    maxAllowedArea.Value = 0.0;
    maxAllowedArea.MinValue = 0.0;
    maxAllowedArea.MaxValue = 500000.0;
    maxAllowedArea.Step = 5.0;
    _params.push_back(maxAllowedArea);

    OpParameter enableVerdict;
    enableVerdict.Name = "enableVerdict";
    enableVerdict.DisplayName = "启用节点缺陷 OK/NG 判定";
    enableVerdict.Tooltip = "根据允许最大缺陷数与单缺陷面积上限给出节点 PASS/FAIL 状态";
    enableVerdict.Type = ParamType::CheckBox;
    enableVerdict.Value = true;
    _params.push_back(enableVerdict);
}

std::string SurfaceDefectFlowNode::GetPrincipleDoc() const
{
    return "### 🛡️ 表面缺陷检测 (Surface Defect Inspection)\n\n"
           "1. 接收原图与位置修正 `FixturePose`，将 **识别 ROI** 仿射对齐到当前工件区域并剔除 **屏蔽 ROI**。\n"
           "2. 支持 **局部 Top-Hat/Black-Hat 残差**（抗光照漂移）与 **示教基准图差分 (Golden Diff)** 两种方式。\n"
           "3. 按长度/长宽比归类划痕、凹坑、污渍等缺陷，并输出像素面积与 NG 触发原因。";
}

std::vector<PortDescriptor> SurfaceDefectFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, false }
    };
}

std::vector<PortDescriptor> SurfaceDefectFlowNode::GetOutputPorts() const
{
    return {
        { "out", "缺陷标注图", PortDataType::Image, true },
        { "detections", "结构化缺陷集", PortDataType::Detections, false },
        { "defectCount", "缺陷数量", PortDataType::Numeric, false },
        { "maxDefectArea", "最大缺陷面积", PortDataType::Numeric, false },
        { "passed", "是否合格", PortDataType::Bool, false },
        { "measurements", "缺陷统计数据", PortDataType::Measurements, false }
    };
}

bool SurfaceDefectFlowNode::TeachFromImage(const cv::Mat& refImage, std::string& errorMsg)
{
    if (refImage.empty())
    {
        errorMsg = "示教基准图像为空";
        return false;
    }
    _refImage = EnsureGrayscale(refImage).clone();
    return true;
}

bool SurfaceDefectFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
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

    cv::Mat gray = EnsureGrayscale(inImg);
    cv::Mat blurGray;
    cv::GaussianBlur(gray, blurGray, cv::Size(3, 3), 0.8);

    int mode = GetParamInt("detectMode", 0);
    int diffThresh = GetParamInt("diffThreshold", 25);
    int kSize = std::max(3, GetParamInt("morphKernel", 15) | 1);
    double minArea = GetParamDouble("minDefectArea", 15.0);
    int maxAllowedDefects = GetParamInt("maxAllowedDefects", 0);
    double maxAllowedArea = GetParamDouble("maxAllowedArea", 0.0);

    cv::Mat diffMap;
    if (mode == 1 && !_refImage.empty() && _refImage.size() == blurGray.size())
    {
        cv::Mat alignedRef = _refImage;
        if (posePtr != nullptr && posePtr->HasReference)
        {
            cv::Matx23d m = FixtureTransformUtils::ComputeAffine(*posePtr);
            cv::warpAffine(_refImage, alignedRef, m, blurGray.size(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
        }
        cv::Mat blurRef;
        cv::GaussianBlur(alignedRef, blurRef, cv::Size(3, 3), 0.8);
        cv::absdiff(blurGray, blurRef, diffMap);
    }
    else
    {
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(kSize, kSize));
        cv::Mat topHat, blackHat;
        cv::morphologyEx(blurGray, topHat, cv::MORPH_TOPHAT, kernel);
        cv::morphologyEx(blurGray, blackHat, cv::MORPH_BLACKHAT, kernel);
        cv::max(topHat, blackHat, diffMap);
    }

    cv::Mat defectBin;
    cv::threshold(diffMap, defectBin, diffThresh, 255, cv::THRESH_BINARY);

    RoiRole targetRole = RoiRole::Inspection;
    cv::Mat roiMask = FixtureTransformUtils::RasterizeCompositeMask(_rois, gray.size(), posePtr, &targetRole);
    if (!roiMask.empty())
    {
        cv::bitwise_and(defectBin, roiMask, defectBin);
    }

    cv::Mat cleanKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3));
    cv::morphologyEx(defectBin, defectBin, cv::MORPH_OPEN, cleanKernel);
    cv::morphologyEx(defectBin, defectBin, cv::MORPH_CLOSE, cleanKernel);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(defectBin, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    FlowInspectionPayload payload;
    double maxDefectAreaFound = 0.0;
    double totalDefectArea = 0.0;

    cv::Mat canvas = EnsureBgr(inImg);
    for (const auto& roi : _rois)
    {
        if (roi.Enabled)
        {
            FixtureTransformUtils::DrawRoiOverlay(canvas, roi, posePtr);
        }
    }

    for (const auto& c : contours)
    {
        double area = cv::contourArea(c);
        if (area < minArea)
        {
            continue;
        }

        cv::RotatedRect rr = cv::minAreaRect(c);
        double length = std::max(rr.size.width, rr.size.height);
        double width = std::max(1.0, static_cast<double>(std::min(rr.size.width, rr.size.height)));
        double aspect = length / width;
        cv::Rect box = cv::boundingRect(c);

        FlowDefectItem d;
        if (aspect >= 3.2)
        {
            d.DefectType = "scratch";
            d.DefectDisplayName = "划痕";
        }
        else if (area < 120.0)
        {
            d.DefectType = "pit";
            d.DefectDisplayName = "凹坑/异物";
        }
        else
        {
            d.DefectType = "stain";
            d.DefectDisplayName = "污渍/斑块";
        }
        d.BoundingBox = box;
        d.Area = area;
        d.Length = length;
        d.Width = width;
        d.AspectRatio = aspect;
        d.Angle = rr.angle;
        d.Confidence = std::min(1.0f, static_cast<float>(area / (minArea * 4.0)));

        bool exceedSingleArea = (maxAllowedArea > 0.0 && area > maxAllowedArea);
        d.IsNG = exceedSingleArea;
        if (exceedSingleArea)
        {
            d.RuleTriggered = "单缺陷面积超标";
        }

        payload.Defects.push_back(d);
        totalDefectArea += area;
        maxDefectAreaFound = std::max(maxDefectAreaFound, area);
    }

    int defectCount = static_cast<int>(payload.Defects.size());
    bool countExceed = (defectCount > maxAllowedDefects);
    bool areaExceed = (maxAllowedArea > 0.0 && maxDefectAreaFound > maxAllowedArea);
    bool passed = !countExceed && !areaExceed;

    for (auto& d : payload.Defects)
    {
        if (countExceed)
        {
            d.IsNG = true;
            if (d.RuleTriggered.empty())
            {
                d.RuleTriggered = "缺陷数量超标";
            }
        }
        cv::Scalar color = d.IsNG ? cv::Scalar(0, 0, 235) : cv::Scalar(0, 180, 255);
        cv::rectangle(canvas, d.BoundingBox, color, 2, cv::LINE_AA);
        std::ostringstream lbl;
        lbl << d.DefectType << " " << static_cast<int>(std::round(d.Area)) << "px";
        cv::putText(canvas, lbl.str(), cv::Point(d.BoundingBox.x, std::max(14, d.BoundingBox.y - 4)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.42, color, 1, cv::LINE_AA);
    }

    payload.Statistics["defectCount"] = defectCount;
    payload.Statistics["totalDefectArea"] = totalDefectArea;
    payload.Statistics["maxDefectArea"] = maxDefectAreaFound;
    payload.Measurements["defect.count"] = defectCount;
    payload.Measurements["defect.maxArea"] = maxDefectAreaFound;
    payload.Measurements["defect.totalArea"] = totalDefectArea;

    AddResult("defect.count", "检出缺陷数", static_cast<std::int64_t>(defectCount), "处");
    AddResult("defect.maxArea", "最大缺陷面积", maxDefectAreaFound, "px²");
    AddResult("defect.totalArea", "缺陷总面积", totalDefectArea, "px²");
    AddResult("defect.passed", "表面质检合格", passed);

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("detections", FlowPortPacket::FromInspection(payload));
    output.SetPort("defectCount", FlowPortPacket::FromNumeric(static_cast<double>(defectCount)));
    output.SetPort("maxDefectArea", FlowPortPacket::FromNumeric(maxDefectAreaFound));
    output.SetPort("passed", FlowPortPacket::FromBool(passed));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(payload.Measurements));
    output.PreviewImage = canvas;
    output.InspectionPayload = payload;
    output.StructuredResults = _results;

    if (GetParamBool("enableVerdict", true))
    {
        output.Verdict = passed ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
        if (passed)
        {
            output.VerdictReason = "表面缺陷检测合格 (检出 " + std::to_string(defectCount) + " 处)";
        }
        else if (areaExceed)
        {
            output.VerdictReason = "缺陷面积超标: 最大 " + std::to_string(static_cast<int>(std::round(maxDefectAreaFound))) + " px²";
        }
        else
        {
            output.VerdictReason = "缺陷数量超标: 检出 " + std::to_string(defectCount) + " 处，允许上限 " + std::to_string(maxAllowedDefects);
        }
    }

    return true;
}

void SurfaceDefectFlowNode::SaveExtraState(QJsonObject& obj) const
{
    FlowNodeBase::SaveExtraState(obj);
    QString b64 = EncodeMatPngBase64(_refImage);
    if (!b64.isEmpty())
    {
        obj["refImagePngBase64"] = b64;
    }
}

void SurfaceDefectFlowNode::LoadExtraState(const QJsonObject& obj)
{
    FlowNodeBase::LoadExtraState(obj);
    if (obj.contains("refImagePngBase64"))
    {
        _refImage = DecodeMatPngBase64(obj["refImagePngBase64"].toString());
    }
}

std::string SurfaceDefectFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "defectOut");
    std::ostringstream oss;
    oss << "// 表面缺陷检测 (diffThreshold=" << GetParamInt("diffThreshold", 25)
        << ", minArea=" << GetParamDouble("minDefectArea", 15.0) << ")\n"
        << "cv::Mat " << outVar << " = " << inVar << ".clone();\n";
    return oss.str();
}

std::string SurfaceDefectFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "defect_out");
    std::ostringstream oss;
    oss << "# 表面缺陷检测 (diff_threshold=" << GetParamInt("diffThreshold", 25)
        << ", min_area=" << GetParamDouble("minDefectArea", 15.0) << ")\n"
        << outVar << " = " << inVar << ".copy()\n";
    return oss.str();
}

std::unique_ptr<IFlowNode> SurfaceDefectFlowNode::Clone() const
{
    auto copy = std::make_unique<SurfaceDefectFlowNode>(*this);
    copy->_refImage = _refImage.clone();
    return copy;
}

// ============================================================================
// 3. CaliperMeasureFlowNode
// ============================================================================

CaliperMeasureFlowNode::CaliperMeasureFlowNode()
{
    OpParameter axis;
    axis.Name = "scanAxis";
    axis.DisplayName = "卡尺扫描方向";
    axis.Tooltip = "水平扫描左右边缘间距，或垂直扫描上下边缘间距";
    axis.Type = ParamType::ComboBox;
    axis.EnumOptions = { "水平扫描 (X 方向宽度)", "垂直扫描 (Y 方向高度)" };
    axis.Value = 0;
    _params.push_back(axis);

    OpParameter gradThresh;
    gradThresh.Name = "gradientThreshold";
    gradThresh.DisplayName = "边缘梯度阈值";
    gradThresh.Tooltip = "一维投影平均梯度大于该值才视为有效边缘";
    gradThresh.Type = ParamType::DoubleSlider;
    gradThresh.Value = 12.0;
    gradThresh.MinValue = 1.0;
    gradThresh.MaxValue = 150.0;
    gradThresh.Step = 1.0;
    _params.push_back(gradThresh);

    OpParameter minDist;
    minDist.Name = "minDistance";
    minDist.DisplayName = "最小合格间距 (px)";
    minDist.Tooltip = "测量间距下限";
    minDist.Type = ParamType::DoubleSlider;
    minDist.Value = 10.0;
    minDist.MinValue = 0.0;
    minDist.MaxValue = 4096.0;
    minDist.Step = 1.0;
    _params.push_back(minDist);

    OpParameter maxDist;
    maxDist.Name = "maxDistance";
    maxDist.DisplayName = "最大合格间距 (px)";
    maxDist.Tooltip = "测量间距上限";
    maxDist.Type = ParamType::DoubleSlider;
    maxDist.Value = 500.0;
    maxDist.MinValue = 1.0;
    maxDist.MaxValue = 4096.0;
    maxDist.Step = 1.0;
    _params.push_back(maxDist);

    OpParameter enableVerdict;
    enableVerdict.Name = "enableVerdict";
    enableVerdict.DisplayName = "启用公差 OK/NG 判定";
    enableVerdict.Tooltip = "开启后根据最小/最大间距公差判定 PASS/FAIL";
    enableVerdict.Type = ParamType::CheckBox;
    enableVerdict.Value = true;
    _params.push_back(enableVerdict);
}

std::string CaliperMeasureFlowNode::GetPrincipleDoc() const
{
    return "### 📏 卡尺间距测量 (Caliper Measure)\n\n"
           "沿绑定位置修正后的 **测量 ROI** 投影灰度波形，提取最强起止边缘对并计算精确间距，支持上下公差范围判别。";
}

std::vector<PortDescriptor> CaliperMeasureFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, false }
    };
}

std::vector<PortDescriptor> CaliperMeasureFlowNode::GetOutputPorts() const
{
    return {
        { "out", "测量标注图", PortDataType::Image, true },
        { "distance", "实测间距 (px)", PortDataType::Numeric, false },
        { "passed", "尺寸是否合格", PortDataType::Bool, false },
        { "measurements", "尺寸测量明细", PortDataType::Measurements, false },
        { "detections", "结构化测量载体", PortDataType::Detections, false }
    };
}

bool CaliperMeasureFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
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

    cv::Mat gray = EnsureGrayscale(inImg);
    RoiRegion measRoi;
    bool hasRoi = false;
    for (const auto& roi : _rois)
    {
        if (roi.Enabled && (roi.Role == RoiRole::Measurement || roi.Role == RoiRole::Inspection))
        {
            measRoi = roi;
            hasRoi = true;
            break;
        }
    }

    cv::Mat patch;
    cv::Matx23d patchToSrc(1.0, 0.0, 0.0, 0.0, 1.0, 0.0);
    if (hasRoi)
    {
        if (!FixtureTransformUtils::ExtractAlignedRoiPatch(gray, measRoi, posePtr, {}, patch, &patchToSrc))
        {
            errorMsg = "测量 ROI 超出图像有效范围";
            return false;
        }
    }
    else
    {
        patch = gray;
    }

    int axis = GetParamInt("scanAxis", 0);
    double gradThresh = GetParamDouble("gradientThreshold", 12.0);
    cv::Mat proj;
    if (axis == 0)
    {
        cv::reduce(patch, proj, 0, cv::REDUCE_AVG, CV_64F);
    }
    else
    {
        cv::reduce(patch, proj, 1, cv::REDUCE_AVG, CV_64F);
        proj = proj.t();
    }

    int len = proj.cols;
    std::vector<double> grads(len, 0.0);
    for (int i = 1; i + 1 < len; ++i)
    {
        grads[i] = std::abs(proj.at<double>(0, i + 1) - proj.at<double>(0, i - 1)) * 0.5;
    }

    int firstEdge = -1;
    int lastEdge = -1;
    double bestLeftGrad = gradThresh;
    double bestRightGrad = gradThresh;
    int mid = len / 2;

    for (int i = 1; i < mid; ++i)
    {
        if (grads[i] >= bestLeftGrad)
        {
            bestLeftGrad = grads[i];
            firstEdge = i;
        }
    }
    for (int i = std::max(mid, 1); i + 1 < len; ++i)
    {
        if (grads[i] >= bestRightGrad)
        {
            bestRightGrad = grads[i];
            lastEdge = i;
        }
    }

    bool edgeFound = (firstEdge >= 0 && lastEdge > firstEdge);
    double distance = edgeFound ? static_cast<double>(lastEdge - firstEdge) : 0.0;
    double minDist = GetParamDouble("minDistance", 10.0);
    double maxDist = std::max(minDist, GetParamDouble("maxDistance", 500.0));
    bool passed = edgeFound && (distance >= minDist && distance <= maxDist);

    cv::Mat canvas = EnsureBgr(inImg);
    if (hasRoi)
    {
        FixtureTransformUtils::DrawRoiOverlay(canvas, measRoi, posePtr);
    }

    if (edgeFound)
    {
        cv::Scalar lineColor = passed ? cv::Scalar(0, 230, 80) : cv::Scalar(0, 0, 235);
        cv::Point2d p1Local = (axis == 0)
            ? cv::Point2d(firstEdge, patch.rows * 0.5)
            : cv::Point2d(patch.cols * 0.5, firstEdge);
        cv::Point2d p2Local = (axis == 0)
            ? cv::Point2d(lastEdge, patch.rows * 0.5)
            : cv::Point2d(patch.cols * 0.5, lastEdge);
        cv::Point2d p1 = FixtureTransformUtils::ApplyAffinePoint(p1Local, patchToSrc);
        cv::Point2d p2 = FixtureTransformUtils::ApplyAffinePoint(p2Local, patchToSrc);
        cv::line(canvas, p1, p2, lineColor, 2, cv::LINE_AA);
        cv::circle(canvas, p1, 4, lineColor, -1, cv::LINE_AA);
        cv::circle(canvas, p2, 4, lineColor, -1, cv::LINE_AA);

        std::ostringstream txt;
        txt << std::fixed << std::setprecision(1) << distance << " px";
        cv::putText(canvas, txt.str(), cv::Point(static_cast<int>((p1.x + p2.x) * 0.5), static_cast<int>((p1.y + p2.y) * 0.5) - 8),
                    cv::FONT_HERSHEY_SIMPLEX, 0.55, lineColor, 2, cv::LINE_AA);
    }

    FlowInspectionPayload payload;
    payload.Measurements["caliper.found"] = edgeFound;
    payload.Measurements["caliper.distance"] = distance;
    payload.Measurements["caliper.passed"] = passed;

    AddResult("caliper.found", "边缘对检出", edgeFound);
    AddResult("caliper.distance", "实测间距", distance, "px");
    AddResult("caliper.passed", "公差合格", passed);

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("distance", FlowPortPacket::FromNumeric(distance));
    output.SetPort("passed", FlowPortPacket::FromBool(passed));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(payload.Measurements));
    output.SetPort("detections", FlowPortPacket::FromInspection(payload));
    output.PreviewImage = canvas;
    output.InspectionPayload = payload;
    output.StructuredResults = _results;

    if (GetParamBool("enableVerdict", true))
    {
        output.Verdict = passed ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
        if (!edgeFound)
        {
            output.VerdictReason = "卡尺测量失败: 未检测到有效起止边缘对";
        }
        else if (passed)
        {
            output.VerdictReason = "尺寸测量合格: " + std::to_string(distance) + " px";
        }
        else
        {
            output.VerdictReason = "尺寸超差: 实测 " + std::to_string(distance) + " px，公差 [" +
                                   std::to_string(minDist) + ", " + std::to_string(maxDist) + "]";
        }
    }
    return true;
}

std::string CaliperMeasureFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "caliperOut");
    return "cv::Mat " + outVar + " = " + inVar + ".clone(); // 卡尺边缘间距测量\n";
}

std::string CaliperMeasureFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "caliper_out");
    return outVar + " = " + inVar + ".copy()  # 卡尺边缘间距测量\n";
}
