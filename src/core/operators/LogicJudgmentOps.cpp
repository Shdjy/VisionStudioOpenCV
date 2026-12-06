#include "LogicJudgmentOps.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

// ============================================================================
// 1. ThresholdCompareFlowNode
// ============================================================================

ThresholdCompareFlowNode::ThresholdCompareFlowNode()
{
    OpParameter metricKey;
    metricKey.Name = "metricKey";
    metricKey.DisplayName = "指标键名 (留空直接读Numeric端口)";
    metricKey.Tooltip = "例如 blob.count、defect.count、locate.score、caliper.distance、contours.count";
    metricKey.Type = ParamType::FilePath; // 复用文本输入框控件
    metricKey.Value = std::string("");
    _params.push_back(metricKey);

    OpParameter op;
    op.Name = "compareOp";
    op.DisplayName = "比较操作符";
    op.Tooltip = "选择数值合格判定规则";
    op.Type = ParamType::ComboBox;
    op.EnumOptions = { "区间 [min, max]", ">= min", "<= max", "== min", "!= min" };
    op.Value = 0;
    _params.push_back(op);

    OpParameter minVal;
    minVal.Name = "minValue";
    minVal.DisplayName = "下限 / 目标值 (min)";
    minVal.Tooltip = "区间下限或单值比较基准";
    minVal.Type = ParamType::DoubleSlider;
    minVal.Value = 1.0;
    minVal.MinValue = -1000000.0;
    minVal.MaxValue = 1000000.0;
    minVal.Step = 1.0;
    _params.push_back(minVal);

    OpParameter maxVal;
    maxVal.Name = "maxValue";
    maxVal.DisplayName = "上限 (max)";
    maxVal.Tooltip = "仅在区间或 <= max 时使用";
    maxVal.Type = ParamType::DoubleSlider;
    maxVal.Value = 100.0;
    maxVal.MinValue = -1000000.0;
    maxVal.MaxValue = 1000000.0;
    maxVal.Step = 1.0;
    _params.push_back(maxVal);

    OpParameter tol;
    tol.Name = "tolerance";
    tol.DisplayName = "浮点相等容差";
    tol.Tooltip = "用于 == / != 判定时的浮点精度容差";
    tol.Type = ParamType::DoubleSlider;
    tol.Value = 0.001;
    tol.MinValue = 0.0;
    tol.MaxValue = 100.0;
    tol.Step = 0.01;
    _params.push_back(tol);
}

std::string ThresholdCompareFlowNode::GetPrincipleDoc() const
{
    return "### ⚖️ 数值阈值比较判定 (Threshold Compare)\n\n"
           "从上游节点获取标量 `Numeric` 或结构化 `Measurements` 中的指定字段，执行范围或比较判别，输出布尔信号与节点 OK/NG 状态。";
}

std::vector<PortDescriptor> ThresholdCompareFlowNode::GetInputPorts() const
{
    return {
        { "numeric", "输入数值", PortDataType::Numeric, false },
        { "measurements", "测量数据字典", PortDataType::Measurements, false }
    };
}

std::vector<PortDescriptor> ThresholdCompareFlowNode::GetOutputPorts() const
{
    return {
        { "passed", "判定结果", PortDataType::Bool, true },
        { "value", "提取的实测值", PortDataType::Numeric, false },
        { "measurements", "透传测量数据", PortDataType::Measurements, false }
    };
}

bool ThresholdCompareFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    double actual = 0.0;
    bool hasValue = false;
    std::string key = GetParamString("metricKey");

    const FlowPortPacket* measPkt = input.FindPort("measurements");
    QJsonObject measObj = measPkt ? measPkt->GetMeasurements() : QJsonObject();

    if (!key.empty() && measPkt != nullptr && measObj.contains(QString::fromStdString(key)))
    {
        QJsonValue val = measObj.value(QString::fromStdString(key));
        if (val.isBool())
        {
            actual = val.toBool() ? 1.0 : 0.0;
            hasValue = true;
        }
        else if (val.isDouble())
        {
            actual = val.toDouble();
            hasValue = true;
        }
    }

    if (!hasValue)
    {
        const FlowPortPacket* numPkt = input.FindPort("numeric");
        if (numPkt != nullptr && numPkt->Valid)
        {
            actual = numPkt->GetNumeric();
            hasValue = true;
        }
    }

    if (!hasValue && measPkt != nullptr && !measObj.isEmpty())
    {
        // 键名为空且有字典时取第一个数值字段
        for (auto it = measObj.begin(); it != measObj.end(); ++it)
        {
            if (it.value().isDouble())
            {
                actual = it.value().toDouble();
                key = it.key().toStdString();
                hasValue = true;
                break;
            }
        }
    }

    if (!hasValue)
    {
        errorMsg = "未接收到有效数值输入或指定的 metricKey 不存在";
        output.Verdict = NodeVerdictStatus::Fail;
        output.VerdictReason = errorMsg;
        return false;
    }

    int op = GetParamInt("compareOp", 0);
    double minVal = GetParamDouble("minValue", 1.0);
    double maxVal = GetParamDouble("maxValue", 100.0);
    double tol = GetParamDouble("tolerance", 0.001);

    bool passed = false;
    switch (op)
    {
        case 0: // [min, max]
            passed = (actual >= minVal && actual <= std::max(minVal, maxVal));
            break;
        case 1: // >= min
            passed = (actual >= minVal);
            break;
        case 2: // <= max
            passed = (actual <= maxVal);
            break;
        case 3: // == min
            passed = (std::abs(actual - minVal) <= tol);
            break;
        case 4: // != min
            passed = (std::abs(actual - minVal) > tol);
            break;
        default:
            break;
    }

    std::ostringstream reason;
    reason << (key.empty() ? "实测值" : key) << " = " << std::fixed << std::setprecision(3) << actual
           << (passed ? " (合格)" : " (超限 NG)");

    AddResult("compare.value", "实测值", actual);
    AddResult("compare.passed", "比较合格", passed);

    output.SetPort("passed", FlowPortPacket::FromBool(passed));
    output.SetPort("value", FlowPortPacket::FromNumeric(actual));
    if (!measObj.isEmpty())
    {
        output.SetPort("measurements", FlowPortPacket::FromMeasurements(measObj));
    }
    output.PreviewImage = input.SourceImage;
    output.StructuredResults = _results;
    output.Verdict = passed ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
    output.VerdictReason = reason.str();
    return true;
}

std::string ThresholdCompareFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "numeric", "metricVal");
    std::string outVar = ResolveVar(outputVars, "passed", "isPass");
    std::ostringstream oss;
    oss << "bool " << outVar << " = (" << inVar << " >= " << GetParamDouble("minValue", 1.0)
        << " && " << inVar << " <= " << GetParamDouble("maxValue", 100.0) << ");\n";
    return oss.str();
}

std::string ThresholdCompareFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "numeric", "metric_val");
    std::string outVar = ResolveVar(outputVars, "passed", "is_pass");
    std::ostringstream oss;
    oss << outVar << " = (" << GetParamDouble("minValue", 1.0) << " <= " << inVar
        << " <= " << GetParamDouble("maxValue", 100.0) << ")\n";
    return oss.str();
}

// ============================================================================
// 2. LogicGateFlowNode
// ============================================================================

LogicGateFlowNode::LogicGateFlowNode()
{
    OpParameter gateType;
    gateType.Name = "gateType";
    gateType.DisplayName = "逻辑运算模式";
    gateType.Tooltip = "AND: 所有输入均为 True 时合格；OR: 任一输入为 True 合格；NOT: 取反 in1；XOR: 异或";
    gateType.Type = ParamType::ComboBox;
    gateType.EnumOptions = { "AND (全部合格为 OK)", "OR (任一合格为 OK)", "NOT (取反 in1)", "XOR (奇偶异或)" };
    gateType.Value = 0;
    _params.push_back(gateType);
}

std::string LogicGateFlowNode::GetPrincipleDoc() const
{
    return "### 🔗 逻辑门汇总 (Logic Gate)\n\n"
           "汇集多个识别 ROI 或判定节点的 `Bool` 结果，执行工业常用 `AND / OR / NOT / XOR` 逻辑归约，向终审节点或条件分支输出统一判定信号。";
}

std::vector<PortDescriptor> LogicGateFlowNode::GetInputPorts() const
{
    return {
        { "in1", "信号输入 1", PortDataType::Bool, true },
        { "in2", "信号输入 2", PortDataType::Bool, false },
        { "in3", "信号输入 3", PortDataType::Bool, false },
        { "in4", "信号输入 4", PortDataType::Bool, false }
    };
}

std::vector<PortDescriptor> LogicGateFlowNode::GetOutputPorts() const
{
    return {
        { "passed", "汇总判定结果", PortDataType::Bool, true },
        { "ngCount", "NG 路数统计", PortDataType::Numeric, false }
    };
}

bool LogicGateFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    std::vector<bool> inputSignals;
    for (const char* pName : { "in1", "in2", "in3", "in4" })
    {
        const FlowPortPacket* pkt = input.FindPort(pName);
        if (pkt != nullptr && pkt->Valid)
        {
            inputSignals.push_back(pkt->GetBool());
        }
    }

    if (inputSignals.empty())
    {
        errorMsg = "逻辑门至少需要 1 个有效布尔输入信号";
        return false;
    }

    int ngCount = 0;
    for (bool s : inputSignals)
    {
        if (!s)
        {
            ngCount++;
        }
    }

    int gate = GetParamInt("gateType", 0);
    bool passed = false;
    switch (gate)
    {
        case 0: // AND
            passed = (ngCount == 0);
            break;
        case 1: // OR
            passed = (ngCount < static_cast<int>(inputSignals.size()));
            break;
        case 2: // NOT
            passed = !inputSignals[0];
            break;
        case 3: // XOR
        {
            bool acc = false;
            for (bool s : inputSignals)
            {
                acc = (acc != s);
            }
            passed = acc;
            break;
        }
        default:
            break;
    }

    AddResult("logic.inputCount", "接入信号路数", static_cast<std::int64_t>(inputSignals.size()));
    AddResult("logic.ngCount", "NG 路数", static_cast<std::int64_t>(ngCount));
    AddResult("logic.passed", "逻辑输出", passed);

    output.SetPort("passed", FlowPortPacket::FromBool(passed));
    output.SetPort("ngCount", FlowPortPacket::FromNumeric(static_cast<double>(ngCount)));
    output.PreviewImage = input.SourceImage;
    output.StructuredResults = _results;
    output.Verdict = passed ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
    output.VerdictReason = passed
        ? "多路逻辑汇总通过 (OK)"
        : ("多路逻辑汇总不合格: 共 " + std::to_string(ngCount) + " 路信号为 NG");
    return true;
}

std::string LogicGateFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string in1 = ResolveVar(inputVars, "in1", "cond1");
    std::string in2 = ResolveVar(inputVars, "in2", "true");
    std::string outVar = ResolveVar(outputVars, "passed", "logicPass");
    int gate = GetParamInt("gateType", 0);
    if (gate == 1)
    {
        return "bool " + outVar + " = (" + in1 + " || " + in2 + ");\n";
    }
    if (gate == 2)
    {
        return "bool " + outVar + " = (!" + in1 + ");\n";
    }
    return "bool " + outVar + " = (" + in1 + " && " + in2 + ");\n";
}

std::string LogicGateFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string in1 = ResolveVar(inputVars, "in1", "cond1");
    std::string in2 = ResolveVar(inputVars, "in2", "True");
    std::string outVar = ResolveVar(outputVars, "passed", "logic_pass");
    int gate = GetParamInt("gateType", 0);
    if (gate == 1)
    {
        return outVar + " = (" + in1 + " or " + in2 + ")\n";
    }
    if (gate == 2)
    {
        return outVar + " = (not " + in1 + ")\n";
    }
    return outVar + " = (" + in1 + " and " + in2 + ")\n";
}

// ============================================================================
// 3. ConditionBranchFlowNode
// ============================================================================

ConditionBranchFlowNode::ConditionBranchFlowNode()
{
    OpParameter invert;
    invert.Name = "invertCondition";
    invert.DisplayName = "反转条件极性";
    invert.Tooltip = "勾选后将输入条件取反再路由分支";
    invert.Type = ParamType::CheckBox;
    invert.Value = false;
    _params.push_back(invert);
}

std::string ConditionBranchFlowNode::GetPrincipleDoc() const
{
    return "### 🔀 条件分支路由 (If / Else Branch)\n\n"
           "接收上游定位或判定的布尔状态，控制流程图只执行激活侧 (`trueOut` 或 `falseOut`) 的下游节点，避免定位失败后无效算子浪费耗时。";
}

std::vector<PortDescriptor> ConditionBranchFlowNode::GetInputPorts() const
{
    return {
        { "condition", "分支条件信号", PortDataType::Bool, true },
        { "in", "透传图像", PortDataType::Image, false }
    };
}

std::vector<PortDescriptor> ConditionBranchFlowNode::GetOutputPorts() const
{
    return {
        { "trueOut", "True 分支输出图", PortDataType::Image, false },
        { "falseOut", "False 分支输出图", PortDataType::Image, false },
        { "condition", "生效条件值", PortDataType::Bool, false }
    };
}

bool ConditionBranchFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string& errorMsg)
{
    ClearResults();
    const FlowPortPacket* condPkt = input.FindPort("condition");
    if (condPkt == nullptr || !condPkt->Valid)
    {
        errorMsg = "条件分支缺少有效的布尔条件输入";
        return false;
    }

    bool cond = condPkt->GetBool();
    if (GetParamBool("invertCondition", false))
    {
        cond = !cond;
    }

    cv::Mat img = input.GetImageOrFallback("in", true);
    output.BranchActivations["trueOut"] = cond;
    output.BranchActivations["falseOut"] = !cond;
    output.BranchActivations["condition"] = true;

    if (!img.empty())
    {
        if (cond)
        {
            output.SetPort("trueOut", FlowPortPacket::FromImage(img));
        }
        else
        {
            output.SetPort("falseOut", FlowPortPacket::FromImage(img));
        }
    }
    output.SetPort("condition", FlowPortPacket::FromBool(cond));
    output.PreviewImage = img;
    output.Verdict = NodeVerdictStatus::Neutral;
    output.VerdictReason = cond ? "命中 True 分支" : "命中 False 分支";

    AddResult("branch.taken", "命中分支", std::string(cond ? "True 分支" : "False 分支"));
    output.StructuredResults = _results;
    return true;
}

std::string ConditionBranchFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>&) const
{
    std::string condVar = ResolveVar(inputVars, "condition", "branchCond");
    return "// 条件分支路由: if (" + condVar + ") { /* True 分支 */ } else { /* False 分支 */ }\n";
}

std::string ConditionBranchFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>&) const
{
    std::string condVar = ResolveVar(inputVars, "condition", "branch_cond");
    return "# 条件分支路由: if " + condVar + ": ... else: ...\n";
}

// ============================================================================
// 4. FinalVerdictFlowNode
// ============================================================================

FinalVerdictFlowNode::FinalVerdictFlowNode()
{
    OpParameter logicMode;
    logicMode.Name = "logicMode";
    logicMode.DisplayName = "多路信号终审策略";
    logicMode.Tooltip = "AND: 所有接入判定均合格才放行；OR: 任一合格即放行";
    logicMode.Type = ParamType::ComboBox;
    logicMode.EnumOptions = { "AND (全部合格为 OK)", "OR (任一合格为 OK)" };
    logicMode.Value = 0;
    _params.push_back(logicMode);

    OpParameter checkDefects;
    checkDefects.Name = "requireNoNgDefects";
    checkDefects.DisplayName = "存在 NG 缺陷强制整图 NG";
    checkDefects.Tooltip = "若连接的检测集里包含任意标记为 IsNG 的缺陷，则终审直接判 NG";
    checkDefects.Type = ParamType::CheckBox;
    checkDefects.Value = true;
    _params.push_back(checkDefects);

    OpParameter drawBanner;
    drawBanner.Name = "drawVerdictBanner";
    drawBanner.DisplayName = "图像叠加 PASS/FAIL 徽标";
    drawBanner.Tooltip = "在输出预览图右上角绘制工业质检结果徽标";
    drawBanner.Type = ParamType::CheckBox;
    drawBanner.Value = true;
    _params.push_back(drawBanner);
}

std::string FinalVerdictFlowNode::GetPrincipleDoc() const
{
    return "### 🏁 全局终审输出 (Final OK/NG Verdict)\n\n"
           "作为整个算法流程图的汇总结算点，综合多路判定布尔量与检测明细，输出标准工业 OK/NG 决策结果并用于智能质检驾驶舱与批量测试。";
}

std::vector<PortDescriptor> FinalVerdictFlowNode::GetInputPorts() const
{
    return {
        { "in", "主显示图像", PortDataType::Image, false },
        { "judge1", "判定信号 1", PortDataType::Bool, false },
        { "judge2", "判定信号 2", PortDataType::Bool, false },
        { "judge3", "判定信号 3", PortDataType::Bool, false },
        { "detections", "结构化检测集", PortDataType::Detections, false },
        { "measurements", "测量数据字典", PortDataType::Measurements, false }
    };
}

std::vector<PortDescriptor> FinalVerdictFlowNode::GetOutputPorts() const
{
    return {
        { "out", "终审结果图", PortDataType::Image, true },
        { "passed", "最终 OK/NG", PortDataType::Bool, true },
        { "detections", "汇总检测集", PortDataType::Detections, false },
        { "measurements", "汇总测量数据", PortDataType::Measurements, false }
    };
}

bool FinalVerdictFlowNode::Execute(const FlowNodeInput& input, FlowNodeOutput& output, std::string&)
{
    ClearResults();
    std::vector<bool> bools;
    FlowInspectionPayload mergedPayload;
    QJsonObject mergedMeas;

    for (const auto& pkt : input.UpstreamPackets)
    {
        if (!pkt.Valid)
        {
            continue;
        }
        if (pkt.Type == PortDataType::Bool)
        {
            bools.push_back(pkt.GetBool());
        }
        else if (pkt.Type == PortDataType::Detections)
        {
            FlowInspectionPayload p = pkt.GetInspection();
            mergedPayload.Objects.insert(mergedPayload.Objects.end(), p.Objects.begin(), p.Objects.end());
            mergedPayload.Defects.insert(mergedPayload.Defects.end(), p.Defects.begin(), p.Defects.end());
            for (auto it = p.Measurements.begin(); it != p.Measurements.end(); ++it)
            {
                mergedMeas[it.key()] = it.value();
            }
        }
        else if (pkt.Type == PortDataType::Measurements)
        {
            QJsonObject m = pkt.GetMeasurements();
            for (auto it = m.begin(); it != m.end(); ++it)
            {
                mergedMeas[it.key()] = it.value();
            }
        }
    }

    int logicMode = GetParamInt("logicMode", 0);
    bool boolPassed = true;
    if (!bools.empty())
    {
        if (logicMode == 0)
        {
            boolPassed = std::all_of(bools.begin(), bools.end(), [](bool v) { return v; });
        }
        else
        {
            boolPassed = std::any_of(bools.begin(), bools.end(), [](bool v) { return v; });
        }
    }

    bool defectNg = false;
    if (GetParamBool("requireNoNgDefects", true))
    {
        for (const auto& d : mergedPayload.Defects)
        {
            if (d.IsNG)
            {
                defectNg = true;
                break;
            }
        }
    }

    bool finalPass = boolPassed && !defectNg;

    cv::Mat canvas = EnsureBgr(input.GetImageOrFallback("in", true));
    if (!canvas.empty() && GetParamBool("drawVerdictBanner", true))
    {
        std::string badge = finalPass ? "PASS [ OK ]" : "FAIL [ NG ]";
        cv::Scalar bg = finalPass ? cv::Scalar(0, 155, 0) : cv::Scalar(0, 0, 200);
        int base = 0;
        cv::Size sz = cv::getTextSize(badge, cv::FONT_HERSHEY_DUPLEX, 0.9, 2, &base);
        int pad = 12;
        int x2 = canvas.cols - pad;
        int x1 = std::max(4, x2 - sz.width - 24);
        int y1 = pad;
        int y2 = std::min(canvas.rows - 4, y1 + sz.height + 18);
        if (x2 > x1 + 10 && y2 > y1 + 10)
        {
            cv::rectangle(canvas, cv::Point(x1, y1), cv::Point(x2, y2), bg, -1);
            cv::rectangle(canvas, cv::Point(x1, y1), cv::Point(x2, y2), cv::Scalar(255, 255, 255), 2);
            cv::putText(canvas, badge, cv::Point(x1 + 12, y1 + sz.height + 5),
                        cv::FONT_HERSHEY_DUPLEX, 0.9, cv::Scalar(255, 255, 255), 2, cv::LINE_AA);
        }
    }

    mergedPayload.Measurements = mergedMeas;

    AddResult("verdict.passed", "终审合格", finalPass);
    AddResult("verdict.objectCount", "目标总数", static_cast<std::int64_t>(mergedPayload.Objects.size()));
    AddResult("verdict.defectCount", "缺陷总数", static_cast<std::int64_t>(mergedPayload.Defects.size()));

    output.SetPort("out", FlowPortPacket::FromImage(canvas));
    output.SetPort("passed", FlowPortPacket::FromBool(finalPass));
    output.SetPort("detections", FlowPortPacket::FromInspection(mergedPayload));
    output.SetPort("measurements", FlowPortPacket::FromMeasurements(mergedMeas));
    output.PreviewImage = canvas;
    output.InspectionPayload = mergedPayload;
    output.StructuredResults = _results;
    output.Verdict = finalPass ? NodeVerdictStatus::Pass : NodeVerdictStatus::Fail;
    output.VerdictReason = finalPass ? "终审合格 (PASS / OK)" : "终审不合格 (FAIL / NG)";
    return true;
}

std::string FinalVerdictFlowNode::GenerateCppCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "finalOut");
    std::string passVar = ResolveVar(outputVars, "passed", "finalPassed");
    return "cv::Mat " + outVar + " = " + inVar + ".clone();\nbool " + passVar + " = true; // 终审汇总判定\n";
}

std::string FinalVerdictFlowNode::GeneratePythonCode(
    const std::map<std::string, std::string>& inputVars,
    const std::map<std::string, std::string>& outputVars) const
{
    std::string inVar = ResolveVar(inputVars, "in", "src");
    std::string outVar = ResolveVar(outputVars, "out", "final_out");
    std::string passVar = ResolveVar(outputVars, "passed", "final_passed");
    return outVar + " = " + inVar + ".copy()\n" + passVar + " = True  # 终审汇总判定\n";
}
