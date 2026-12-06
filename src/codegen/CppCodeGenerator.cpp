#include "CppCodeGenerator.h"
#include <sstream>

std::string CppCodeGenerator::Generate(const PipelineManager& pipeline, const std::string& inputImagePath) const
{
    std::stringstream ss;
    ss << "/**\n"
       << " * ============================================================================\n"
       << " * 由 VisionStudio OpenCV 自动生成的 C++ 机器视觉处理流水线代码\n"
       << " * 环境依赖: OpenCV 4.x / 3.x, C++11 及以上\n"
       << " * ============================================================================\n"
       << " */\n\n"
       << "#include <opencv2/opencv.hpp>\n"
       << "#include <iostream>\n"
       << "#include <vector>\n"
       << "#include <algorithm>\n"
       << "#include <cmath>\n"
       << "#include <sstream>\n"
       << "#include <random>\n"
       << "#include <chrono>\n\n"
       << "int main(int argc, char** argv)\n"
       << "{\n"
       << "    // 1. 读取输入图像\n"
       << "    std::string imagePath = \"" << inputImagePath << "\";\n"
       << "    if (argc > 1)\n"
       << "    {\n"
       << "        imagePath = argv[1];\n"
       << "    }\n\n"
       << "    cv::Mat src = cv::imread(imagePath);\n"
       << "    if (src.empty())\n"
       << "    {\n"
       << "        std::cerr << \"[Error] 无法读取图像文件: \" << imagePath << std::endl;\n"
       << "        return -1;\n"
       << "    }\n\n"
       << "    std::cout << \"[Info] 图像加载成功，尺寸: \" << src.cols << \"x\" << src.rows << \" 通道: \" << src.channels() << std::endl;\n\n"
       << "    // 2. 初始化流水线变量与计时\n"
       << "    auto startTime = std::chrono::high_resolution_clock::now();\n\n"
       << "    cv::Mat source_image = src.clone();\n\n";

    int branchCount = pipeline.GetBranchCount();
    std::string lastOverallVar = "source_image";

    for (int b = 0; b < branchCount; ++b)
    {
        std::string branchName = pipeline.GetBranchName(b);
        std::string branchVarPrefix = (b == 0) ? "main" : ("branch_" + std::to_string(b));
        std::string branchSrcVar = (b == 0) ? "src" : (branchVarPrefix + "_src");

        ss << "    // ========================================================================\n"
           << "    // 分支 " << b << ": " << branchName << "\n"
           << "    // ========================================================================\n";

        if (b > 0)
        {
            ss << "    cv::Mat " << branchSrcVar << " = " << lastOverallVar << ".clone();\n";
        }

        int activeStepCount = 0;
        int stepCount = pipeline.GetBranchStepCount(b);
        for (int i = 0; i < stepCount; ++i)
        {
            const PipelineStep* step = pipeline.GetBranchStep(b, i);
            if (!step || !step->GetOpNode() || !step->IsEnabled())
            {
                continue;
            }

            activeStepCount++;
            IOpNode* op = step->GetOpNode();
            std::string inVar = (activeStepCount == 1) ? branchSrcVar : (branchVarPrefix + "_step_" + std::to_string(activeStepCount - 1) + "_out");
            std::string outVar = branchVarPrefix + "_step_" + std::to_string(activeStepCount) + "_out";

            ss << "    // --- [" << branchName << "] Step " << activeStepCount << ": " << op->GetDisplayName() << " ---\n"
               << "    cv::Mat " << outVar << ";\n"
               << "    {\n";

            std::string codeChunk = op->GenerateCppCode(inVar, outVar);
            std::istringstream codeStream(codeChunk);
            std::string line;
            while (std::getline(codeStream, line))
            {
                ss << "        " << line << "\n";
            }

            ss << "    }\n\n";
        }

        std::string branchFinalVar = (activeStepCount == 0) ? branchSrcVar : (branchVarPrefix + "_step_" + std::to_string(activeStepCount) + "_out");
        std::string branchOutVar = (b == 0) ? "main_pipeline_out" : ("branch_" + std::to_string(b) + "_out");
        ss << "    cv::Mat " << branchOutVar << " = " << branchFinalVar << ";\n\n";

        if (b == pipeline.GetActiveBranchIndex() || b == 0)
        {
            lastOverallVar = branchOutVar;
        }
    }

    ss << "    auto endTime = std::chrono::high_resolution_clock::now();\n"
       << "    double elapsedMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();\n"
       << "    std::cout << \"[Success] 流水线执行完毕，总耗时: \" << elapsedMs << \" ms\" << std::endl;\n\n"
       << "    // 3. 结果显示与保存\n"
       << "    cv::namedWindow(\"VisionStudio Pipeline Output\", cv::WINDOW_NORMAL);\n"
       << "    cv::imshow(\"VisionStudio Pipeline Output\", " << lastOverallVar << ");\n"
       << "    cv::imwrite(\"output_result.jpg\", " << lastOverallVar << ");\n"
       << "    std::cout << \"[Info] 结果已保存至 output_result.jpg，按任意键退出...\" << std::endl;\n"
       << "    cv::waitKey(0);\n"
       << "    cv::destroyAllWindows();\n\n"
       << "    return 0;\n"
       << "}\n";

    return ss.str();
}

std::string CppCodeGenerator::GenerateFlow(const FlowGraph& flowGraph, const std::string& inputImagePath) const
{
    std::stringstream ss;
    ss << "/**\n"
       << " * 由 VisionStudio OpenCV 自动生成的 DAG 流程图 C++ 代码\n"
       << " */\n\n"
       << "#include <opencv2/opencv.hpp>\n"
       << "#include <iostream>\n"
       << "#include <chrono>\n\n"
       << "int main(int argc, char** argv)\n"
       << "{\n"
       << "    std::string imagePath = (argc > 1) ? argv[1] : \"" << inputImagePath << "\";\n"
       << "    cv::Mat src = cv::imread(imagePath);\n"
       << "    if (src.empty()) { return -1; }\n\n";

    std::vector<std::string> order;
    std::string sortErr;
    if (!flowGraph.TopologicalSort(order, sortErr))
    {
        ss << "    // 拓扑排序失败: " << sortErr << "\n    return -1;\n}\n";
        return ss.str();
    }

    std::map<std::string, std::map<std::string, std::string>> nodeOutVars;
    std::string lastImgVar = "src";
    int stepNum = 0;

    for (const auto& nodeId : order)
    {
        const FlowGraphNode* gn = flowGraph.FindNode(nodeId);
        if (!gn || !gn->Node || !gn->Enabled)
        {
            continue;
        }
        stepNum++;
        std::map<std::string, std::string> inputVars;
        for (const auto& edge : flowGraph.GetEdges())
        {
            if (edge.TargetNodeId == nodeId)
            {
                auto srcIt = nodeOutVars.find(edge.SourceNodeId);
                if (srcIt != nodeOutVars.end())
                {
                    auto pIt = srcIt->second.find(edge.SourcePort);
                    if (pIt != srcIt->second.end())
                    {
                        inputVars[edge.TargetPort] = pIt->second;
                    }
                }
            }
        }
        if (inputVars.find("in") == inputVars.end())
        {
            inputVars["in"] = "src";
        }

        std::map<std::string, std::string> outputVars;
        for (const auto& p : gn->Node->GetOutputPorts())
        {
            std::string varName = "n" + std::to_string(stepNum) + "_" + p.Name;
            outputVars[p.Name] = varName;
            if (p.Type == PortDataType::Image)
            {
                lastImgVar = varName;
            }
        }
        nodeOutVars[nodeId] = outputVars;

        ss << "    // --- Step " << stepNum << ": " << gn->Node->GetDisplayName() << " ---\n";
        for (const auto& p : gn->Node->GetOutputPorts())
        {
            if (p.Type == PortDataType::Image && gn->Node->GetTypeName() != "ImageSource")
            {
                ss << "    cv::Mat " << outputVars[p.Name] << ";\n";
            }
        }
        std::string chunk = gn->Node->GenerateCppCode(inputVars, outputVars);
        std::istringstream cs(chunk);
        std::string line;
        while (std::getline(cs, line))
        {
            ss << "    " << line << "\n";
        }
        ss << "\n";
    }

    ss << "    cv::imshow(\"VisionStudio Flow Output\", " << lastImgVar << ");\n"
       << "    cv::waitKey(0);\n"
       << "    return 0;\n"
       << "}\n";
    return ss.str();
}
