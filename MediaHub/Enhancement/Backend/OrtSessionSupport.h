#pragma once

#include "../Core/IInferenceBackend.h"

#include <onnxruntime_cxx_api.h>

#include <cstddef>
#include <string>
#include <vector>

// ------------------------------------------------------------------
// 供 CpuBackend / DirectMLBackend 共用的 ONNX Runtime 辅助函数。
//
// 抽出来的原因：两个后端在输入校验、输出读取、错误文案上的
// 规则必须完全一致，否则"CPU 与 GPU 结果一致性测试"会受
// 非推理因素（比如一边做 clamp 一边不做）干扰。
// ------------------------------------------------------------------

namespace MediaHub::Enhancement::OrtSupport
{
    // Ort::Env 是进程级对象，创建两份会直接抛出
    // "Env is already in use" 之类的错误。
    // 所有后端、主程序与测试程序必须共用同一个 Env。
    Ort::Env& sharedEnvironment();

    // 把 {1,3,H,W} 这样的形状格式化成 "[1, 3, 640, 480]"
    std::string shapeToString(const std::vector<int64_t>& shape);

    // 模型输入/输出信息，用于调试日志
    std::string describeIo(
        Ort::Session& session,
        bool isInput,
        size_t index,
        const std::string& name);

    // 读取模型某个输入/输出的形状。动态维度以 -1 返回。
    std::vector<int64_t> ioShape(
        Ort::Session& session,
        bool isInput,
        size_t index);

    // 校验 Tensor 的 shape 与数据长度是否自洽
    bool validateInputTensor(
        const Tensor& input,
        std::string& error);

    // 从 Ort::Value 读取 float32 输出
    bool readOutputTensor(
        Ort::Value& value,
        Tensor& output,
        std::string& error);

    // 统一的 ONNX Runtime 异常转文案（带 OrtErrorCode）
    std::string describeOrtException(
        const char* action,
        const Ort::Exception& exception);
}
