#include "OrtSessionSupport.h"

#include <limits>
#include <sstream>
#include <stdexcept>

namespace MediaHub::Enhancement::OrtSupport
{
    Ort::Env& sharedEnvironment()
    {
        static Ort::Env environment{
            ORT_LOGGING_LEVEL_WARNING,
            "MediaHub"
        };

        return environment;
    }

    std::string shapeToString(const std::vector<int64_t>& shape)
    {
        std::ostringstream stream;
        stream << "[";

        for (size_t i = 0; i < shape.size(); ++i)
        {
            if (i != 0)
                stream << ", ";

            stream << shape[i];
        }

        stream << "]";

        return stream.str();
    }

    std::string describeIo(
        Ort::Session& session,
        bool isInput,
        size_t index,
        const std::string& name)
    {
        Ort::TypeInfo typeInfo = isInput
            ? session.GetInputTypeInfo(index)
            : session.GetOutputTypeInfo(index);

        const auto tensorInfo = typeInfo.GetTensorTypeAndShapeInfo();

        std::ostringstream stream;
        stream << (isInput ? "输入" : "输出")
               << index
               << " 名称=" << name
               << " 元素类型=" << static_cast<int>(tensorInfo.GetElementType())
               << " 形状=" << shapeToString(tensorInfo.GetShape());

        return stream.str();
    }

    std::vector<int64_t> ioShape(
        Ort::Session& session,
        bool isInput,
        size_t index)
    {
        try
        {
            Ort::TypeInfo typeInfo = isInput
                ? session.GetInputTypeInfo(index)
                : session.GetOutputTypeInfo(index);

            const auto tensorInfo = typeInfo.GetTensorTypeAndShapeInfo();

            return tensorInfo.GetShape();
        }
        catch (...)
        {
            return {};
        }
    }

    bool validateInputTensor(
        const Tensor& input,
        std::string& error)
    {
        if (input.shape.empty() || input.data.empty())
        {
            error = "输入张量为空。";
            return false;
        }

        size_t expectedSize = 1;

        for (const int64_t dimension : input.shape)
        {
            if (dimension <= 0)
            {
                error = "输入张量存在非法维度。";
                return false;
            }

            const size_t value = static_cast<size_t>(dimension);

            if (expectedSize > std::numeric_limits<size_t>::max() / value)
            {
                error = "输入张量过大。";
                return false;
            }

            expectedSize *= value;
        }

        if (expectedSize != input.data.size())
        {
            error = "输入张量形状与数据长度不一致。";
            return false;
        }

        return true;
    }

    bool readOutputTensor(
        Ort::Value& value,
        Tensor& output,
        std::string& error)
    {
        if (!value.IsTensor())
        {
            error = "模型输出不是张量。";
            return false;
        }

        auto info = value.GetTensorTypeAndShapeInfo();

        if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
        {
            error = "当前只支持 float32 模型输出。";
            return false;
        }

        output.shape = info.GetShape();

        const size_t elementCount = info.GetElementCount();
        const float* data = value.GetTensorData<float>();

        // 直接整块拷贝。这里刻意不做 min/max/mean 统计：
        // 4K 输出有两千多万个 float，逐元素扫描一遍的耗时
        // 与一次 tile 推理是一个量级，会白吃掉 GPU 的性能优势。
        output.data.assign(data, data + elementCount);

        return true;
    }

    std::string describeOrtException(
        const char* action,
        const Ort::Exception& exception)
    {
        std::ostringstream stream;
        stream << action
               << "（错误码 "
               << static_cast<int>(exception.GetOrtErrorCode())
               << "）："
               << exception.what();

        return stream.str();
    }
}
