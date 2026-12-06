#include "PythonCodeGenerator.h"
#include <sstream>

std::string PythonCodeGenerator::Generate(const PipelineManager& pipeline, const std::string& inputImagePath) const
{
    std::stringstream ss;
    ss << "#!/usr/bin/env python3\n"
       << "# -*- coding: utf-8 -*-\n"
       << "\"\"\"\n"
       << "============================================================================\n"
       << "由 VisionStudio OpenCV 自动生成的 Python 机器视觉处理流水线代码\n"
       << "环境依赖: opencv-python, numpy\n"
       << "安装命令: pip install opencv-python numpy\n"
       << "============================================================================\n"
       << "\"\"\"\n\n"
       << "import cv2\n"
       << "import numpy as np\n"
       << "import sys\n"
       << "import time\n\n\n"
       << "def process_pipeline(image_path: str = \"" << inputImagePath << "\"):\n"
       << "    # 1. 加载图像\n"
       << "    src = cv2.imread(image_path)\n"
       << "    if src is None:\n"
       << "        print(f\"[Error] 无法读取图像: {image_path}\", file=sys.stderr)\n"
       << "        return\n\n"
       << "    h, w = src.shape[:2]\n"
       << "    print(f\"[Info] 成功加载图像: {w}x{h}, 通道数: {src.shape[2] if len(src.shape) == 3 else 1}\")\n\n"
       << "    # 2. 执行流水线处理并计时\n"
       << "    start_time = time.perf_counter()\n\n"
       << "    source_image = src.copy()\n\n";

    int branchCount = pipeline.GetBranchCount();
    std::string lastOverallVar = "source_image";

    for (int b = 0; b < branchCount; ++b)
    {
        std::string branchName = pipeline.GetBranchName(b);
        std::string branchVarPrefix = (b == 0) ? "main" : ("branch_" + std::to_string(b));
        std::string branchSrcVar = (b == 0) ? "src" : (branchVarPrefix + "_src");

        ss << "    # ========================================================================\n"
           << "    # 分支 " << b << ": " << branchName << "\n"
           << "    # ========================================================================\n";

        if (b > 0)
        {
            ss << "    " << branchSrcVar << " = " << lastOverallVar << ".copy()\n";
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

            ss << "    # --- [" << branchName << "] Step " << activeStepCount << ": " << op->GetDisplayName() << " ---\n";

            std::string codeChunk = op->GeneratePythonCode(inVar, outVar);
            std::istringstream codeStream(codeChunk);
            std::string line;
            while (std::getline(codeStream, line))
            {
                ss << "    " << line << "\n";
            }
            ss << "\n";
        }

        std::string branchFinalVar = (activeStepCount == 0) ? branchSrcVar : (branchVarPrefix + "_step_" + std::to_string(activeStepCount) + "_out");
        std::string branchOutVar = (b == 0) ? "main_pipeline_out" : ("branch_" + std::to_string(b) + "_out");
        ss << "    " << branchOutVar << " = " << branchFinalVar << "\n\n";

        if (b == pipeline.GetActiveBranchIndex() || b == 0)
        {
            lastOverallVar = branchOutVar;
        }
    }

    ss << "    elapsed_ms = (time.perf_counter() - start_time) * 1000\n"
       << "    print(f\"[Success] 流水线执行耗时: {elapsed_ms:.2f} ms\")\n\n"
       << "    # 3. 结果显示与存储\n"
       << "    cv2.namedWindow('VisionStudio Output', cv2.WINDOW_NORMAL)\n"
       << "    cv2.imshow('VisionStudio Output', " << lastOverallVar << ")\n"
       << "    cv2.imwrite('output_result.jpg', " << lastOverallVar << ")\n"
       << "    print(\"[Info] 结果已保存至 output_result.jpg，按任意键退出窗口...\")\n"
       << "    cv2.waitKey(0)\n"
       << "    cv2.destroyAllWindows()\n\n\n"
       << "if __name__ == '__main__':\n"
       << "    img_file = sys.argv[1] if len(sys.argv) > 1 else \"" << inputImagePath << "\"\n"
       << "    process_pipeline(img_file)\n";

    return ss.str();
}

std::string PythonCodeGenerator::GenerateFlow(const FlowGraph& flowGraph, const std::string& inputImagePath) const
{
    std::stringstream ss;
    ss << "#!/usr/bin/env python3\n"
       << "# -*- coding: utf-8 -*-\n"
       << "\"\"\"由 VisionStudio OpenCV 自动生成的 DAG 流程图 Python 代码\"\"\"\n\n"
       << "import cv2\n"
       << "import numpy as np\n"
       << "import sys\n\n"
       << "def process_flow(image_path: str = \"" << inputImagePath << "\"):\n"
       << "    src = cv2.imread(image_path)\n"
       << "    if src is None:\n"
       << "        return\n\n";

    std::vector<std::string> order;
    std::string sortErr;
    if (!flowGraph.TopologicalSort(order, sortErr))
    {
        ss << "    # 拓扑排序失败: " << sortErr << "\n";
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

        ss << "    # --- Step " << stepNum << ": " << gn->Node->GetDisplayName() << " ---\n";
        std::string chunk = gn->Node->GeneratePythonCode(inputVars, outputVars);
        std::istringstream cs(chunk);
        std::string line;
        while (std::getline(cs, line))
        {
            ss << "    " << line << "\n";
        }
        ss << "\n";
    }

    ss << "    cv2.imshow('VisionStudio Flow Output', " << lastImgVar << ")\n"
       << "    cv2.waitKey(0)\n\n"
       << "if __name__ == '__main__':\n"
       << "    process_flow(sys.argv[1] if len(sys.argv) > 1 else \"" << inputImagePath << "\")\n";
    return ss.str();
}
