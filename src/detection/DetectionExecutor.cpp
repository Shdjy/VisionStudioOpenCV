#include "DetectionExecutor.h"
#include "../utils/Logger.h"

void DetectionExecutor::OverlayVerdictBadge(cv::Mat& canvas, const InspectionDecision& decision)
{
    if (canvas.empty())
    {
        return;
    }

    if (canvas.channels() == 1)
    {
        cv::cvtColor(canvas, canvas, cv::COLOR_GRAY2BGR);
    }

    bool isOk = decision.IsOK();
    std::string verdictText = isOk ? "PASS [ OK ]" : "FAIL [ NG ]";
    cv::Scalar bgColor = isOk ? cv::Scalar(0, 160, 0) : cv::Scalar(0, 0, 200);
    cv::Scalar textColor(255, 255, 255);

    int baseLine = 0;
    cv::Size textSize = cv::getTextSize(verdictText, cv::FONT_HERSHEY_DUPLEX, 1.0, 2, &baseLine);

    int pad = 12;
    int x2 = canvas.cols - pad;
    int x1 = x2 - textSize.width - 24;
    int y1 = pad;
    int y2 = y1 + textSize.height + 20;

    if (x1 > 0 && y2 < canvas.rows)
    {
        cv::rectangle(canvas, cv::Point(x1, y1), cv::Point(x2, y2), bgColor, -1);
        cv::rectangle(canvas, cv::Point(x1, y1), cv::Point(x2, y2), cv::Scalar(255, 255, 255), 2);
        cv::putText(canvas, verdictText, cv::Point(x1 + 12, y1 + textSize.height + 6),
                    cv::FONT_HERSHEY_DUPLEX, 1.0, textColor, 2, cv::LINE_AA);

        if (!isOk && !decision.Reasons.empty())
        {
            std::string reason = decision.Reasons[0];
            if (reason.length() > 36)
            {
                reason = reason.substr(0, 33) + "...";
            }
            int rBase = 0;
            cv::Size rSize = cv::getTextSize(reason, cv::FONT_HERSHEY_SIMPLEX, 0.45, 1, &rBase);
            int rx1 = x2 - rSize.width - 16;
            int ry1 = y2 + 4;
            int ry2 = ry1 + rSize.height + 10;
            if (rx1 > 0 && ry2 < canvas.rows)
            {
                cv::rectangle(canvas, cv::Point(rx1, ry1), cv::Point(x2, ry2), cv::Scalar(20, 20, 20), -1);
                cv::rectangle(canvas, cv::Point(rx1, ry1), cv::Point(x2, ry2), cv::Scalar(0, 0, 200), 1);
                cv::putText(canvas, reason, cv::Point(rx1 + 8, ry1 + rSize.height + 3),
                            cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(0, 180, 255), 1, cv::LINE_AA);
            }
        }
    }
}

bool DetectionExecutor::ExecuteFlowGraph(
    const cv::Mat& input,
    const FlowGraph& flowGraph,
    const DetectionTask* optionalTaskRules,
    DetectionResult& outResult,
    InspectionDecision& outDecision,
    std::string& errorMsg)
{
    if (input.empty())
    {
        errorMsg = "输入图像为空，无法验证算法流程";
        return false;
    }

    if (flowGraph.GetNodeCount() == 0)
    {
        errorMsg = "当前算法流程图为空，请先在流程图中添加并连接算法节点";
        return false;
    }

    FlowExecutionSummary summary;
    bool execOk = flowGraph.ExecuteIsolated(input, summary);

    outResult = DetectionResult{};
    outResult.ExecutionTimeMs = summary.TotalDurationMs;
    outResult.Visualization = summary.FinalPreviewImage.empty() ? input.clone() : summary.FinalPreviewImage.clone();
    outResult.Measurements = summary.AggregatedPayload.Measurements;
    outResult.Statistics = summary.AggregatedPayload.Statistics;

    for (const auto& obj : summary.AggregatedPayload.Objects)
    {
        BoundingBox b;
        b.Rect = obj.Rect;
        b.ClassId = obj.ClassId;
        b.Confidence = obj.Confidence;
        b.Label = obj.Label;
        b.Center = obj.Center;
        b.Area = obj.Area;
        b.AspectRatio = obj.AspectRatio;
        b.Circularity = obj.Circularity;
        outResult.Objects.push_back(b);
    }

    for (const auto& def : summary.AggregatedPayload.Defects)
    {
        DefectInfo d;
        d.DefectType = def.DefectType;
        d.DefectDisplayName = def.DefectDisplayName;
        d.Confidence = def.Confidence;
        d.BoundingBox = def.BoundingBox;
        d.Mask = def.Mask;
        d.Area = def.Area;
        d.Length = def.Length;
        d.Width = def.Width;
        d.AspectRatio = def.AspectRatio;
        d.Angle = def.Angle;
        d.IsNG = def.IsNG;
        d.RuleTriggered = def.RuleTriggered;
        outResult.Defects.push_back(d);
    }

    outResult.ObjectCount = static_cast<int>(outResult.Objects.size());
    outResult.DefectCount = static_cast<int>(outResult.Defects.size());

    // 记录流程各节点汇总明细到 Statistics 方便面板读取展示
    QJsonArray metricsArr;
    bool hasFinalVerdictNode = false;
    for (const auto& m : summary.NodeMetrics)
    {
        QJsonObject mObj;
        mObj["nodeId"] = QString::fromStdString(m.NodeId);
        mObj["typeName"] = QString::fromStdString(m.TypeName);
        mObj["displayName"] = QString::fromStdString(m.DisplayName);
        mObj["durationMs"] = m.DurationMs;
        mObj["verdict"] = static_cast<int>(m.Verdict);
        mObj["verdictReason"] = QString::fromStdString(m.VerdictReason);
        mObj["errorMessage"] = QString::fromStdString(m.ErrorMessage);
        metricsArr.append(mObj);
        if (m.TypeName == "FinalVerdict")
        {
            hasFinalVerdictNode = true;
        }
    }
    outResult.Statistics["nodeMetrics"] = metricsArr;

    if (!execOk)
    {
        errorMsg = summary.ErrorMessage;
        outDecision = InspectionDecision{};
        outDecision.Status = InspectionStatus::Error;
        outDecision.Reasons = summary.VerdictReasons;
        return false;
    }

    outDecision = InspectionDecision{};
    if (summary.GlobalVerdict == NodeVerdictStatus::Pass)
    {
        outDecision.Status = InspectionStatus::Pass;
        outDecision.Reasons = summary.VerdictReasons;
    }
    else if (summary.GlobalVerdict == NodeVerdictStatus::Fail)
    {
        outDecision.Status = InspectionStatus::Fail;
        outDecision.Reasons = summary.VerdictReasons;
    }
    else if (optionalTaskRules != nullptr && !optionalTaskRules->Rules.isEmpty())
    {
        // 若流程图中未放置判定节点（全是纯特征/OpenCV 节点），则使用方案配置的规则做兜底判定
        outDecision = InspectionRuleEngine::Evaluate(outResult, optionalTaskRules->Rules);
    }
    else
    {
        outDecision.Status = InspectionStatus::Pass;
        outDecision.Reasons.push_back("算法流程执行完成（未配置 NG 判定节点，默认通过）");
    }

    if (!hasFinalVerdictNode)
    {
        OverlayVerdictBadge(outResult.Visualization, outDecision);
    }

    Logger::Info("DetectionExecutor", "流程验证完成，结果: " + InspectionStatusToString(outDecision.Status));
    return true;
}

bool DetectionExecutor::ExecuteTask(
    const cv::Mat& input,
    const DetectionTask& task,
    DetectionResult& outResult,
    InspectionDecision& outDecision,
    std::string& errorMsg)
{
    if (input.empty())
    {
        errorMsg = "输入图像为空，无法执行检测任务";
        return false;
    }

    bool execOk = false;
    switch (task.Type)
    {
        case DetectionTaskType::ObjectCounting:
        {
            ObjectCountConfig cfg = ObjectCountConfig::FromJson(task.Configuration);
            execOk = ObjectCounter::Execute(input, cfg, outResult, errorMsg);
            break;
        }
        case DetectionTaskType::DefectDetection:
        {
            DefectDetectConfig cfg = DefectDetectConfig::FromJson(task.Configuration);
            execOk = DefectDetector::Execute(input, cfg, outResult, errorMsg);
            break;
        }
        case DetectionTaskType::GeometryMeasurement:
        {
            MeasurementConfig cfg = MeasurementConfig::FromJson(task.Configuration);
            execOk = GeometryMeasurement::Execute(input, cfg, outResult, errorMsg);
            break;
        }
        default:
        {
            ObjectCountConfig cfg = ObjectCountConfig::FromJson(task.Configuration);
            execOk = ObjectCounter::Execute(input, cfg, outResult, errorMsg);
            break;
        }
    }

    if (!execOk)
    {
        outDecision.Status = InspectionStatus::Error;
        outDecision.Reasons.push_back("检测算法执行失败: " + errorMsg);
        Logger::Error("DetectionExecutor", "任务 " + task.Name + " 执行失败: " + errorMsg);
        return false;
    }

    outDecision = InspectionRuleEngine::Evaluate(outResult, task.Rules);
    OverlayVerdictBadge(outResult.Visualization, outDecision);

    Logger::Info("DetectionExecutor", "检测任务 [" + task.Name + "] 执行并判定完成，最终结果: " +
                 InspectionStatusToString(outDecision.Status));
    return true;
}
