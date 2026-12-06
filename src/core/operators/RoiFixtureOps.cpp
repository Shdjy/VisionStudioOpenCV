#include "RoiFixtureOps.h"
#include "../../utils/ImageIoUtils.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace
{
cv::Mat RotateImageKeepSize(const cv::Mat& src, double angleDeg)
{
    if (std::abs(angleDeg) < 1e-3)
    {
        return src;
    }
    cv::Point2f center(src.cols * 0.5f, src.rows * 0.5f);
    cv::Mat rot = cv::getRotationMatrix2D(center, angleDeg, 1.0);
    cv::Mat dst;
    cv::warpAffine(src, dst, rot, src.size(), cv::INTER_LINEAR, cv::BORDER_REPLICATE);
    return dst;
}
} // namespace

// ============================================================================
// 1. ImageSourceFlowNode
// ============================================================================

ImageSourceFlowNode::ImageSourceFlowNode()
{
    OpParameter useFile;
    useFile.Name = "useExternalFile";
    useFile.DisplayName = "使用外部图像文件";
    useFile.Tooltip = "关闭时直接读取当前主视口加载或拍摄的图像；开启后读取指定路径图像。";
    useFile.Type = ParamType::CheckBox;
    useFile.Value = false;
    _params.push_back(useFile);

    OpParameter filePath;
    filePath.Name = "filePath";
    filePath.DisplayName = "图像文件路径";
    filePath.Tooltip = "可选离线图像文件路径";
    filePath.Type = ParamType::FilePath;
    filePath.Value = std::string("");
    _params.push_back(filePath);
}

std::string ImageSourceFlowNode::GetPrincipleDoc() const
{
    return "### 📷 图像源节点\n\n"
           "作为 DAG 流程图的起点，将当前检测图像广播输出给定位节点与各识别 ROI 分支。";
}

std::vector<PortDescriptor> ImageSourceFlowNode::GetInputPorts() const
{
    return {};
}

std::vector<PortDescriptor> ImageSourceFlowNode::GetOutputPorts() const
{
    return {
        { "out", "输出图像", PortDataType::Image, true }
    };
}

bool ImageSourceFlowNode::SetParameter(
    const std::string& name,
    const std::variant<int, double, bool, std::string>& value)
{
    bool ok = FlowNodeBase::SetParameter(name, value);
    if (ok && name == "filePath" && std::holds_alternative<std::string>(value))
    {
        if (!std::get<std::string>(value).empty())
        {
            FlowNodeBase::SetParameter("useExternalFile", true);
        }
    }
    return ok;
}

bool ImageSourceFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    cv::Mat img = input.SourceImage;
    if (GetParamBool("useExternalFile", false))
    {
        std::string path = GetParamString("filePath");
        if (path.empty())
        {
            errorMsg = "已勾选外部图像文件但路径为空";
            return false;
        }
        std::string ioErr;
        img = ImageIoUtils::ReadImage(path, cv::IMREAD_COLOR, ioErr);
        if (img.empty())
        {
            errorMsg = "读取图像失败: " + ioErr;
            return false;
        }
    }

    if (img.empty())
    {
        errorMsg = "主视图当前未加载有效图像";
        return false;
    }

    AddResult("image.width", "图像宽度", static_cast<std::int64_t>(img.cols), "px");
    AddResult("image.height", "图像高度", static_cast<std::int64_t>(img.rows), "px");

    output.SetPort("out", FlowPortPacket::FromImage(img));
    output.PreviewImage = img;
    output.StructuredResults = _results;
    output.Verdict = NodeVerdictStatus::Neutral;
    return true;
}

std::string ImageSourceFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>&,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string outVar = ResolveVar(outputVars, "out", "src");
    if (GetParamBool("useExternalFile", false))
    {
        return "cv::Mat " + outVar + " = cv::imread(\"" + GetParamString("filePath") + "\");\n";
    }
    return "// 图像源: " + outVar + " 直接引用当前输入图像\n";
}

std::string ImageSourceFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>&,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string outVar = ResolveVar(outputVars, "out", "src");
    if (GetParamBool("useExternalFile", false))
    {
        return outVar + " = cv2.imread(r\"" + GetParamString("filePath") + "\")\n";
    }
    return "# 图像源: " + outVar + " 直接引用当前输入图像\n";
}

// ============================================================================
// 2. TemplateLocateFlowNode
// ============================================================================

TemplateLocateFlowNode::TemplateLocateFlowNode()
{
    OpParameter tplX;
    tplX.Name = "tplX";
    tplX.DisplayName = "模板框 X (0=自动/定位ROI)";
    tplX.Tooltip = "示教模板裁剪区域左上角 X，为 0 且宽高为 0 时自动取首个定位 ROI 或中心区域";
    tplX.Type = ParamType::IntSlider;
    tplX.Value = 0;
    tplX.MinValue = 0;
    tplX.MaxValue = 8192;
    tplX.Step = 1;
    _params.push_back(tplX);

    OpParameter tplY;
    tplY.Name = "tplY";
    tplY.DisplayName = "模板框 Y";
    tplY.Tooltip = "示教模板裁剪区域左上角 Y";
    tplY.Type = ParamType::IntSlider;
    tplY.Value = 0;
    tplY.MinValue = 0;
    tplY.MaxValue = 8192;
    tplY.Step = 1;
    _params.push_back(tplY);

    OpParameter tplW;
    tplW.Name = "tplW";
    tplW.DisplayName = "模板框宽度";
    tplW.Tooltip = "示教模板裁剪宽度 (0 表示自动)";
    tplW.Type = ParamType::IntSlider;
    tplW.Value = 0;
    tplW.MinValue = 0;
    tplW.MaxValue = 4096;
    tplW.Step = 2;
    _params.push_back(tplW);

    OpParameter tplH;
    tplH.Name = "tplH";
    tplH.DisplayName = "模板框高度";
    tplH.Tooltip = "示教模板裁剪高度 (0 表示自动)";
    tplH.Type = ParamType::IntSlider;
    tplH.Value = 0;
    tplH.MinValue = 0;
    tplH.MaxValue = 4096;
    tplH.Step = 2;
    _params.push_back(tplH);

    OpParameter minScore;
    minScore.Name = "minScore";
    minScore.DisplayName = "最小匹配得分";
    minScore.Tooltip = "低于该相似度得分认为定位失败 (0.10 ~ 0.99)";
    minScore.Type = ParamType::DoubleSlider;
    minScore.Value = 0.65;
    minScore.MinValue = 0.10;
    minScore.MaxValue = 0.99;
    minScore.Step = 0.02;
    _params.push_back(minScore);

    OpParameter angleRange;
    angleRange.Name = "angleRangeDeg";
    angleRange.DisplayName = "角度搜索范围 (±度)";
    angleRange.Tooltip = "为 0 时仅执行平移搜索；大于 0 时在 [-角度, +角度] 内旋转搜索";
    angleRange.Type = ParamType::DoubleSlider;
    angleRange.Value = 0.0;
    angleRange.MinValue = 0.0;
    angleRange.MaxValue = 45.0;
    angleRange.Step = 1.0;
    _params.push_back(angleRange);

    OpParameter angleStep;
    angleStep.Name = "angleStepDeg";
    angleStep.DisplayName = "角度搜索步长 (度)";
    angleStep.Tooltip = "旋转搜索步长";
    angleStep.Type = ParamType::DoubleSlider;
    angleStep.Value = 2.0;
    angleStep.MinValue = 0.5;
    angleStep.MaxValue = 10.0;
    angleStep.Step = 0.5;
    _params.push_back(angleStep);

    OpParameter enableVerdict;
    enableVerdict.Name = "enableVerdict";
    enableVerdict.DisplayName = "定位失败即判定 NG";
    enableVerdict.Tooltip = "启用后当得分低于阈值时节点状态置为 Fail(NG)，可用于触发条件跳过分支";
    enableVerdict.Type = ParamType::CheckBox;
    enableVerdict.Value = true;
    _params.push_back(enableVerdict);
}

std::string TemplateLocateFlowNode::GetPrincipleDoc() const
{
    return "### 📍 模板定位与位置修正 (Template Locate)\n\n"
           "对标海康 VisionMaster 快速匹配/位置修正模块：\n"
           "1. 在标准良品图上通过 `示教基准` 保存目标模板及基准位姿 $(x_0, y_0, \\theta_0)$。\n"
           "2. 运行时在 **定位 ROI** 内搜索匹配目标（支持 $\\pm\\theta$ 旋转粗搜），计算实时中心与角度偏移。\n"
           "3. 通过 `fixture` 端口输出 `FixturePose`，驱动所有下游 **识别/测量/屏蔽 ROI** 自动仿射跟随。";
}

std::vector<PortDescriptor> TemplateLocateFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true }
    };
}

std::vector<PortDescriptor> TemplateLocateFlowNode::GetOutputPorts() const
{
    return {
        { "out", "定位可视化图", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, true },
        { "found", "定位是否成功", PortDataType::Bool, false },
        { "score", "匹配得分", PortDataType::Numeric, false },
        { "measurements", "位姿测量数据", PortDataType::Measurements, false }
    };
}

bool TemplateLocateFlowNode::TeachFromImage(const cv::Mat& refImage, std::string& errorMsg)
{
    if (refImage.empty())
    {
        errorMsg = "示教图像为空";
        return false;
    }

    cv::Mat gray = EnsureGrayscale(refImage);
    cv::Rect tplRect;

    int x = GetParamInt("tplX", 0);
    int y = GetParamInt("tplY", 0);
    int w = GetParamInt("tplW", 0);
    int h = GetParamInt("tplH", 0);

    if (w > 4 && h > 4)
    {
        tplRect = cv::Rect(x, y, w, h) & cv::Rect(0, 0, gray.cols, gray.rows);
    }
    else
    {
        // 优先使用第一个定位 ROI 的内缩区域或精确框作为示教模板
        bool foundRoi = false;
        for (const auto& roi : _rois)
        {
            if (roi.Enabled && roi.Role == RoiRole::Locating)
            {
                cv::Rect r = FixtureTransformUtils::ComputeBoundingRect(roi, gray.size());
                if (r.width >= 8 && r.height >= 8)
                {
                    tplRect = r;
                    foundRoi = true;
                    break;
                }
            }
        }
        if (!foundRoi)
        {
            int cw = std::max(16, gray.cols / 3);
            int ch = std::max(16, gray.rows / 3);
            tplRect = cv::Rect((gray.cols - cw) / 2, (gray.rows - ch) / 2, cw, ch);
        }
    }

    if (tplRect.width < 6 || tplRect.height < 6)
    {
        errorMsg = "示教模板区域过小";
        return false;
    }

    _templatePatch = gray(tplRect).clone();
    _refPose = FixturePose{};
    _refPose.HasReference = true;
    _refPose.Valid = true;
    _refPose.RefCenter = cv::Point2d(tplRect.x + tplRect.width * 0.5, tplRect.y + tplRect.height * 0.5);
    _refPose.RefAngleDeg = 0.0;
    _refPose.RefScale = 1.0;
    _refPose.Center = _refPose.RefCenter;
    _refPose.AngleDeg = 0.0;
    _refPose.Scale = 1.0;
    _refPose.Score = 1.0;

    return true;
}

bool TemplateLocateFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    cv::Mat inImg = input.GetImageOrFallback("in", true);
    if (inImg.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    cv::Mat gray = EnsureGrayscale(inImg);
    if (_templatePatch.empty())
    {
        // 若尚未手动示教，允许按当前配置自动从首张图建立初始模板以便快速调试
        std::string teachErr;
        if (!TeachFromImage(gray, teachErr))
        {
            errorMsg = "模板尚未示教且自动提取失败: " + teachErr;
            return false;
        }
    }

    // 解析定位搜索 ROI（若配置了 Locating ROI 则限定搜索窗）
    cv::Rect searchRect(0, 0, gray.cols, gray.rows);
    for (const auto& roi : _rois)
    {
        if (roi.Enabled && roi.Role == RoiRole::Locating)
        {
            cv::Rect r = FixtureTransformUtils::ComputeBoundingRect(roi, gray.size());
            if (r.width >= _templatePatch.cols && r.height >= _templatePatch.rows)
            {
                searchRect = r;
                break;
            }
        }
    }

    cv::Mat searchArea = gray(searchRect);
    if (searchArea.cols < _templatePatch.cols || searchArea.rows < _templatePatch.rows)
    {
        errorMsg = "搜索区域尺寸小于模板尺寸";
        return false;
    }

    double angleRange = GetParamDouble("angleRangeDeg", 0.0);
    double angleStep = std::max(0.5, GetParamDouble("angleStepDeg", 2.0));
    double minScore = GetParamDouble("minScore", 0.65);

    double bestScore = -1.0;
    cv::Point bestLoc(0, 0);
    double bestAngle = 0.0;

    auto searchAngle = [&](double deg) {
        cv::Mat rotTpl = RotateImageKeepSize(_templatePatch, deg);
        cv::Mat res;
        cv::matchTemplate(searchArea, rotTpl, res, cv::TM_CCOEFF_NORMED);
        double maxVal = 0.0;
        cv::Point maxLoc;
        cv::minMaxLoc(res, nullptr, &maxVal, nullptr, &maxLoc);
        if (maxVal > bestScore)
        {
            bestScore = maxVal;
            bestLoc = maxLoc;
            bestAngle = deg;
        }
    };

    if (angleRange <= 0.1)
    {
        searchAngle(0.0);
    }
    else
    {
        for (double a = -angleRange; a <= angleRange + 1e-6; a += angleStep)
        {
            searchAngle(a);
        }
    }

    bool found = (bestScore >= minScore);
    FixturePose pose = _refPose;
    pose.Valid = found;
    pose.Score = bestScore;
    pose.AngleDeg = bestAngle;
    pose.Center = cv::Point2d(
        searchRect.x + bestLoc.x + _templatePatch.cols * 0.5,
        searchRect.y + bestLoc.y + _templatePatch.rows * 0.5);

    cv::Mat canvas = EnsureBgr(inImg);
    for (const auto& roi : _rois)
    {
        if (roi.Enabled)
        {
            FixtureTransformUtils::DrawRoiOverlay(canvas, roi, nullptr);
        }
    }

    cv::Scalar boxColor = found ? cv::Scalar(0, 230, 80) : cv::Scalar(0, 0, 230);
    cv::RotatedRect matchedBox(
        cv::Point2f(static_cast<float>(pose.Center.x), static_cast<float>(pose.Center.y)),
        cv::Size2f(static_cast<float>(_templatePatch.cols), static_cast<float>(_templatePatch.rows)),
        static_cast<float>(pose.AngleDeg));
    cv::Point2f pts[4];
    matchedBox.points(pts);
    for (int i = 0; i < 4; ++i)
    {
        cv::line(canvas, pts[i], pts[(i + 1) % 4], boxColor, 2, cv::LINE_AA);
    }

    cv::Point centerPt(static_cast<int>(std::round(pose.Center.x)), static_cast<int>(std::round(pose.Center.y)));
    cv::drawMarker(canvas, centerPt, boxColor, cv::MARKER_CROSS, 18, 2, cv::LINE_AA);

    std::ostringstream oss;
    oss << (found ? "LOC OK" : "LOC NG") << " S=" << std::fixed << std::setprecision(2) << bestScore
        << " A=" << std::setprecision(1) << bestAngle << "deg";
    cv::putText(canvas, oss.str(), cv::Point(std::max(8, centerPt.x - 60), std::max(20, centerPt.y - 16)),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, boxColor, 1, cv::LINE_AA);

    AddResult("locate.found", "定位成功", found);
    AddResult("locate.score", "匹配得分", bestScore);
    AddResult("locate.centerX", "中心 X", pose.Center.x, "px");
    AddResult("locate.centerY", "中心 Y", pose.Center.y, "px");
    AddResult("locate.angle", "角度偏移", pose.AngleDeg, "deg");

    QJsonObject measObj;
    measObj["locate.found"] = found;
    measObj["locate.score"] = bestScore;
    measObj["locate.centerX"] = pose.Center.x;
    measObj["locate.centerY"] = pose.Center.y;
    measObj["locate.angle"] = pose.AngleDeg;

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("fixture", FlowPortPacket::FromFixture(pose));
    output.SetPort("found", FlowPortPacket::FromBool(found));
    output.SetPort("score", FlowPortPacket::FromNumeric(bestScore));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(measObj));
    output.PreviewImage = canvas;
    output.StructuredResults = _results;

    if (GetParamBool("enableVerdict", true))
    {
        output.Verdict = found ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
        output.VerdictReason = found
            ? "模板定位成功"
            : "模板定位失败: 最高匹配得分低于阈值";
    }
    else
    {
        output.Verdict = NodeVerdictStatus::Neutral;
    }

    return true;
}

void TemplateLocateFlowNode::SaveExtraState(QJsonObject& obj) const
{
    FlowNodeBase::SaveExtraState(obj);
    obj["refPose"] = _refPose.ToJson();
    QString b64 = EncodeMatPngBase64(_templatePatch);
    if (!b64.isEmpty())
    {
        obj["templatePngBase64"] = b64;
    }
}

void TemplateLocateFlowNode::LoadExtraState(const QJsonObject& obj)
{
    FlowNodeBase::LoadExtraState(obj);
    if (obj.contains("refPose"))
    {
        _refPose = FixturePose::FromJson(obj["refPose"].toObject());
    }
    if (obj.contains("templatePngBase64"))
    {
        _templatePatch = DecodeMatPngBase64(obj["templatePngBase64"].toString());
    }
}

std::string TemplateLocateFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "locOut");
    std::string fixVar = ResolveVar(outputVars, "fixture", "fixturePose");
    std::ostringstream oss;
    oss << "// 模板定位与位置修正 (minScore=" << GetParamDouble("minScore", 0.65) << ")\n"
        << "cv::Mat " << outVar << " = " << inVar << ".clone();\n"
        << "// cv::matchTemplate(..., TM_CCOEFF_NORMED) 计算实时中心并生成 " << fixVar << "\n";
    return oss.str();
}

std::string TemplateLocateFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "loc_out");
    std::string fixVar = ResolveVar(outputVars, "fixture", "fixture_pose");
    std::ostringstream oss;
    oss << "# 模板定位与位置修正 (min_score=" << GetParamDouble("minScore", 0.65) << ")\n"
        << outVar << " = " << inVar << ".copy()\n"
        << fixVar << " = {\"center\": (0.0, 0.0), \"angle\": 0.0, \"valid\": True}  # matchTemplate 结果\n";
    return oss.str();
}

std::unique_ptr<IFlowNode> TemplateLocateFlowNode::Clone() const
{
    auto copy = std::make_unique<TemplateLocateFlowNode>(*this);
    copy->_templatePatch = _templatePatch.clone();
    return copy;
}

// ============================================================================
// 3. CircleLocateFlowNode
// ============================================================================

CircleLocateFlowNode::CircleLocateFlowNode()
{
    OpParameter minR;
    minR.Name = "minRadius";
    minR.DisplayName = "最小搜索半径 (px)";
    minR.Tooltip = "待定位圆的最小半径";
    minR.Type = ParamType::IntSlider;
    minR.Value = 12;
    minR.MinValue = 3;
    minR.MaxValue = 2000;
    minR.Step = 1;
    _params.push_back(minR);

    OpParameter maxR;
    maxR.Name = "maxRadius";
    maxR.DisplayName = "最大搜索半径 (px)";
    maxR.Tooltip = "待定位圆的最大半径";
    maxR.Type = ParamType::IntSlider;
    maxR.Value = 200;
    maxR.MinValue = 5;
    maxR.MaxValue = 4000;
    maxR.Step = 1;
    _params.push_back(maxR);

    OpParameter param2;
    param2.Name = "accumulatorThreshold";
    param2.DisplayName = "霍夫圆累加阈值";
    param2.Tooltip = "越小越灵敏，越大抗干扰越强";
    param2.Type = ParamType::DoubleSlider;
    param2.Value = 35.0;
    param2.MinValue = 8.0;
    param2.MaxValue = 200.0;
    param2.Step = 1.0;
    _params.push_back(param2);

    OpParameter enableVerdict;
    enableVerdict.Name = "enableVerdict";
    enableVerdict.DisplayName = "未检出圆即判定 NG";
    enableVerdict.Tooltip = "开启后未找到圆时节点状态标记为 Fail(NG)";
    enableVerdict.Type = ParamType::CheckBox;
    enableVerdict.Value = true;
    _params.push_back(enableVerdict);
}

std::string CircleLocateFlowNode::GetPrincipleDoc() const
{
    return "### ⭕ 圆定位与位置修正 (Circle Locate)\n\n"
           "在 **定位 ROI** 内利用梯度霍夫圆检测定位圆形特征中心，并支持基准示教记录 $(x_0, y_0)$，输出 `FixturePose` 供后续识别 ROI 平移跟随。";
}

std::vector<PortDescriptor> CircleLocateFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true }
    };
}

std::vector<PortDescriptor> CircleLocateFlowNode::GetOutputPorts() const
{
    return {
        { "out", "定位可视化图", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, true },
        { "found", "定位是否成功", PortDataType::Bool, false },
        { "radius", "拟合半径", PortDataType::Numeric, false },
        { "measurements", "圆心与半径数据", PortDataType::Measurements, false }
    };
}

bool CircleLocateFlowNode::FindBestCircle(
    const cv::Mat& gray,
    const cv::Rect& searchRect,
    cv::Point2d& outCenter,
    double& outRadius) const
{
    cv::Mat sub = gray(searchRect);
    cv::Mat blurred;
    cv::GaussianBlur(sub, blurred, cv::Size(5, 5), 1.2);

    int minR = GetParamInt("minRadius", 12);
    int maxR = std::max(minR + 1, GetParamInt("maxRadius", 200));
    double param2 = GetParamDouble("accumulatorThreshold", 35.0);

    std::vector<cv::Vec3f> circles;
    cv::HoughCircles(
        blurred,
        circles,
        cv::HOUGH_GRADIENT,
        1.0,
        std::max(10.0, static_cast<double>(minR)),
        100.0,
        param2,
        minR,
        maxR);

    if (circles.empty())
    {
        return false;
    }

    outCenter = cv::Point2d(searchRect.x + circles[0][0], searchRect.y + circles[0][1]);
    outRadius = static_cast<double>(circles[0][2]);
    return true;
}

bool CircleLocateFlowNode::TeachFromImage(const cv::Mat& refImage, std::string& errorMsg)
{
    if (refImage.empty())
    {
        errorMsg = "示教图像为空";
        return false;
    }

    cv::Mat gray = EnsureGrayscale(refImage);
    cv::Rect searchRect(0, 0, gray.cols, gray.rows);
    for (const auto& roi : _rois)
    {
        if (roi.Enabled && roi.Role == RoiRole::Locating)
        {
            cv::Rect r = FixtureTransformUtils::ComputeBoundingRect(roi, gray.size());
            if (!r.empty())
            {
                searchRect = r;
                break;
            }
        }
    }

    cv::Point2d center;
    double radius = 0.0;
    if (!FindBestCircle(gray, searchRect, center, radius))
    {
        errorMsg = "示教图像中未检出符合半径范围的圆";
        return false;
    }

    _refPose = FixturePose{};
    _refPose.HasReference = true;
    _refPose.Valid = true;
    _refPose.RefCenter = center;
    _refPose.RefAngleDeg = 0.0;
    _refPose.RefScale = 1.0;
    _refPose.Center = center;
    _refPose.Score = 1.0;
    return true;
}

bool CircleLocateFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    cv::Mat inImg = input.GetImageOrFallback("in", true);
    if (inImg.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    cv::Mat gray = EnsureGrayscale(inImg);
    cv::Rect searchRect(0, 0, gray.cols, gray.rows);
    for (const auto& roi : _rois)
    {
        if (roi.Enabled && roi.Role == RoiRole::Locating)
        {
            cv::Rect r = FixtureTransformUtils::ComputeBoundingRect(roi, gray.size());
            if (!r.empty())
            {
                searchRect = r;
                break;
            }
        }
    }

    cv::Point2d center(0.0, 0.0);
    double radius = 0.0;
    bool found = FindBestCircle(gray, searchRect, center, radius);

    FixturePose pose = _refPose;
    pose.Valid = found;
    pose.Center = center;
    pose.AngleDeg = 0.0;
    pose.Score = found ? 1.0 : 0.0;
    if (found && !pose.HasReference)
    {
        pose.HasReference = true;
        pose.RefCenter = center;
        pose.RefAngleDeg = 0.0;
        pose.RefScale = 1.0;
    }

    cv::Mat canvas = EnsureBgr(inImg);
    for (const auto& roi : _rois)
    {
        if (roi.Enabled)
        {
            FixtureTransformUtils::DrawRoiOverlay(canvas, roi, nullptr);
        }
    }

    if (found)
    {
        cv::Point c(static_cast<int>(std::round(center.x)), static_cast<int>(std::round(center.y)));
        cv::circle(canvas, c, static_cast<int>(std::round(radius)), cv::Scalar(0, 230, 80), 2, cv::LINE_AA);
        cv::drawMarker(canvas, c, cv::Scalar(0, 230, 80), cv::MARKER_CROSS, 16, 2, cv::LINE_AA);
    }

    AddResult("circle.found", "是否检出圆", found);
    AddResult("circle.centerX", "圆心 X", center.x, "px");
    AddResult("circle.centerY", "圆心 Y", center.y, "px");
    AddResult("circle.radius", "圆半径", radius, "px");

    QJsonObject measObj;
    measObj["circle.found"] = found;
    measObj["circle.centerX"] = center.x;
    measObj["circle.centerY"] = center.y;
    measObj["circle.radius"] = radius;

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("fixture", FlowPortPacket::FromFixture(pose));
    output.SetPort("found", FlowPortPacket::FromBool(found));
    output.SetPort("radius", FlowPortPacket::FromNumeric(radius));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(measObj));
    output.PreviewImage = canvas;
    output.StructuredResults = _results;

    if (GetParamBool("enableVerdict", true))
    {
        output.Verdict = found ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
        output.VerdictReason = found ? "圆定位成功" : "未在定位 ROI 内找到目标圆";
    }
    return true;
}

void CircleLocateFlowNode::SaveExtraState(QJsonObject& obj) const
{
    FlowNodeBase::SaveExtraState(obj);
    obj["refPose"] = _refPose.ToJson();
}

void CircleLocateFlowNode::LoadExtraState(const QJsonObject& obj)
{
    FlowNodeBase::LoadExtraState(obj);
    if (obj.contains("refPose"))
    {
        _refPose = FixturePose::FromJson(obj["refPose"].toObject());
    }
}

std::string CircleLocateFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "circleLocOut");
    return "cv::Mat " + outVar + " = " + inVar + ".clone(); // HoughCircles 圆定位并输出 FixturePose\n";
}

std::string CircleLocateFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "circle_loc_out");
    return outVar + " = " + inVar + ".copy()  # cv2.HoughCircles 圆定位并输出 FixturePose\n";
}

std::unique_ptr<IFlowNode> CircleLocateFlowNode::Clone() const
{
    return std::make_unique<CircleLocateFlowNode>(*this);
}

// ============================================================================
// 4. RoiExtractFixtureFlowNode
// ============================================================================

RoiExtractFixtureFlowNode::RoiExtractFixtureFlowNode()
{
    OpParameter drawOverlay;
    drawOverlay.Name = "drawRoiOverlay";
    drawOverlay.DisplayName = "预览叠加全图 ROI 边框";
    drawOverlay.Tooltip = "输出子图始终为裁剪/拉正后的纯净图像供后续算子计算，同时预览可展示跟随框。";
    drawOverlay.Type = ParamType::CheckBox;
    drawOverlay.Value = false;
    _params.push_back(drawOverlay);

    OpParameter failOnMissingFixture;
    failOnMissingFixture.Name = "failIfFixtureInvalid";
    failOnMissingFixture.DisplayName = "定位失效时节点报错";
    failOnMissingFixture.Tooltip = "当连接了位置修正端口但定位失败时，停止提取或回退原始坐标";
    failOnMissingFixture.Type = ParamType::CheckBox;
    failOnMissingFixture.Value = true;
    _params.push_back(failOnMissingFixture);
}

std::string RoiExtractFixtureFlowNode::GetPrincipleDoc() const
{
    return "### ✂️ 识别 ROI 位置修正提取 (ROI Fixture Extract)\n\n"
           "1. 接收原图与定位节点输出的 `FixturePose`。\n"
           "2. 将节点上的 **识别 ROI** 按位姿平移旋转跟随，并扣除 **屏蔽 ROI**（置黑）。\n"
           "3. 将拉正裁剪后的 ROI 图像输出给任意标准 OpenCV 算子（高斯滤波、二值化、Canny、形态学、轮廓等），实现完整算子库复用。";
}

std::vector<PortDescriptor> RoiExtractFixtureFlowNode::GetInputPorts() const
{
    return {
        { "in", "输入图像", PortDataType::Image, true },
        { "fixture", "位置修正基准", PortDataType::FixturePose, false }
    };
}

std::vector<PortDescriptor> RoiExtractFixtureFlowNode::GetOutputPorts() const
{
    return {
        { "out", "提取的 ROI 子图", PortDataType::Image, true },
        { "rois", "变换后的 ROI", PortDataType::RoiCollection, false }
    };
}

bool RoiExtractFixtureFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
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
        if (!pose.Valid && GetParamBool("failIfFixtureInvalid", true))
        {
            errorMsg = "上游位置修正基准无效（定位失败）";
            output.Verdict = NodeVerdictStatus::Fail;
            output.VerdictReason = errorMsg;
            return false;
        }
        if (pose.Valid)
        {
            posePtr = &pose;
        }
    }

    // 收集第一个有效的识别/测量 ROI 与全部屏蔽 ROI
    RoiRegion primaryRoi;
    bool hasPrimary = false;
    std::vector<RoiRegion> excludeMasks;
    std::vector<RoiRegion> transformedRois;

    for (const auto& roi : _rois)
    {
        if (!roi.Enabled)
        {
            continue;
        }
        RoiRegion tr = (posePtr != nullptr) ? FixtureTransformUtils::TransformRoi(roi, *posePtr) : roi;
        transformedRois.push_back(tr);

        if (roi.Role == RoiRole::ExcludeMask)
        {
            excludeMasks.push_back(roi);
        }
        else if (!hasPrimary && (roi.Role == RoiRole::Inspection || roi.Role == RoiRole::Measurement || roi.Role == RoiRole::Locating))
        {
            primaryRoi = roi;
            hasPrimary = true;
        }
    }

    cv::Mat patch;
    if (!hasPrimary)
    {
        // 未绘制 ROI 时退化为全图（仍扣除屏蔽区）
        patch = inImg.clone();
        if (!excludeMasks.empty())
        {
            cv::Mat mask = FixtureTransformUtils::RasterizeCompositeMask(_rois, inImg.size(), posePtr, nullptr);
            cv::Mat invMask;
            cv::bitwise_not(mask, invMask);
            patch.setTo(cv::Scalar::all(0), invMask);
        }
    }
    else
    {
        if (!FixtureTransformUtils::ExtractAlignedRoiPatch(inImg, primaryRoi, posePtr, excludeMasks, patch))
        {
            errorMsg = "ROI 区域超出图像有效范围";
            return false;
        }
    }

    cv::Mat preview = patch.clone();
    if (GetParamBool("drawRoiOverlay", false))
    {
        preview = EnsureBgr(inImg);
        for (const auto& roi : _rois)
        {
            if (roi.Enabled)
            {
                FixtureTransformUtils::DrawRoiOverlay(preview, roi, posePtr);
            }
        }
    }

    AddResult("roi.width", "提取宽度", static_cast<std::int64_t>(patch.cols), "px");
    AddResult("roi.height", "提取高度", static_cast<std::int64_t>(patch.rows), "px");

    output.SetPort("out", FlowPortPacket::FromImage(patch));
    output.SetPort("rois", FlowPortPacket::FromRois(transformedRois));
    output.PreviewImage = preview;
    output.StructuredResults = _results;
    output.Verdict = NodeVerdictStatus::Neutral;
    return true;
}

std::string RoiExtractFixtureFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "roiPatch");
    std::ostringstream oss;
    oss << "// 位置修正与识别 ROI 提取\n"
        << "cv::Mat " << outVar << " = " << inVar << ".clone();\n";
    return oss.str();
}

std::string RoiExtractFixtureFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "roi_patch");
    std::ostringstream oss;
    oss << "# 位置修正与识别 ROI 提取\n"
        << outVar << " = " << inVar << ".copy()\n";
    return oss.str();
}
