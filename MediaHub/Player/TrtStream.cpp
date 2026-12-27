#include "Player/TrtStream.h"
#include "Util/AppLog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QProcessEnvironment>
#include <QStringList>

namespace
{
    // 默认解释器：装着 tensorrt / cuda-python / opencv 的那个 Python。
    // 换机器时用 MEDIAHUB_TRT_PYTHON 覆盖即可。
    const char* kDefaultPython =
        "C:/Users/28933/AppData/Local/Doubao/User Data/sandbox_runtime/bases/"
        "443d029cf52a32ab98529bf54f395ce1/python/python.exe";

    QString quote(const QString& s)
    {
        return QStringLiteral("\"") + QString(s).replace(QLatin1Char('"'), QStringLiteral("\\\"")) +
               QStringLiteral("\"");
    }
}

TrtStream::TrtStream(LogFn log)
    : m_log(std::move(log))
{
}

TrtStream::~TrtStream()
{
    stop();
}

void TrtStream::log(const QString& text)
{
    if (m_log)
    {
        m_log(text);
    }

    AppLog::write("trt", text);
}

QString TrtStream::pythonPath()
{
    const QString fromEnv = qEnvironmentVariable("MEDIAHUB_TRT_PYTHON");
    if (!fromEnv.isEmpty() && QFileInfo::exists(fromEnv))
    {
        return fromEnv;
    }
    return QString::fromLatin1(kDefaultPython);
}

QString TrtStream::helperPath()
{
    const QString fromEnv = qEnvironmentVariable("MEDIAHUB_TRT_HELPER");
    if (!fromEnv.isEmpty() && QFileInfo::exists(fromEnv))
    {
        return fromEnv;
    }

    // exe 同级 → 往上找仓库根下的 tools/trt_upscale
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList candidates;
    candidates << appDir + QStringLiteral("/tools/trt_upscale/trt_helper.py");
    QDir dir(appDir);
    for (int i = 0; i < 7; ++i)
    {
        candidates << dir.absolutePath() + QStringLiteral("/tools/trt_upscale/trt_helper.py");
        candidates << dir.absolutePath() + QStringLiteral("/../tools/trt_upscale/trt_helper.py");
        if (!dir.cdUp())
        {
            break;
        }
    }
    for (const QString& c : candidates)
    {
        if (QFileInfo::exists(c))
        {
            return QDir::cleanPath(QFileInfo(c).absoluteFilePath());
        }
    }
    return QString();
}

bool TrtStream::start(const QString& inputFile, const QString& modelPath, double startSeconds,
                      const QString& referer, const QString& cookie, int outHeight)
{
    stop();

    const QString py = pythonPath();
    const QString helper = helperPath();
    if (!QFileInfo::exists(py))
    {
        log(QStringLiteral("TRT：找不到 Python 解释器 %1（可用 MEDIAHUB_TRT_PYTHON 指定）").arg(py));
        return false;
    }
    if (helper.isEmpty())
    {
        log(QStringLiteral("TRT：找不到 tools/trt_upscale/trt_helper.py"));
        return false;
    }
    if (!QFileInfo::exists(modelPath))
    {
        log(QStringLiteral("TRT：找不到模型 %1").arg(modelPath));
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    if (!CreatePipe(&m_readPipe, &m_writePipe, &sa, 1 << 20))
    {
        log(QStringLiteral("TRT：CreatePipe 失败 %1").arg(GetLastError()));
        return false;
    }
    SetHandleInformation(m_readPipe, HANDLE_FLAG_INHERIT, 0);

    QString cmdline =
        quote(py) + QStringLiteral(" ") + quote(helper) +
        QStringLiteral(" --input ") + quote(inputFile) +
        QStringLiteral(" --model ") + quote(modelPath) +
        QStringLiteral(" --start ") + QString::number(startSeconds, 'f', 3) +
        QStringLiteral(" --stdout");

    if (!referer.isEmpty())
    {
        cmdline += QStringLiteral(" --referer ") + quote(referer);
    }
    if (!cookie.isEmpty())
    {
        cmdline += QStringLiteral(" --cookie ") + quote(cookie);
    }
    if (outHeight > 0)
    {
        cmdline += QStringLiteral(" --out-height ") + QString::number(outHeight);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = m_writePipe;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    std::wstring wcmd = cmdline.toStdWString();
    const BOOL ok = CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    // 父进程必须立刻关掉写端，否则子进程结束后 read 端永远等不到 EOF。
    CloseHandle(m_writePipe);
    m_writePipe = nullptr;

    if (!ok)
    {
        log(QStringLiteral("TRT：CreateProcess 失败 %1").arg(GetLastError()));
        CloseHandle(m_readPipe);
        m_readPipe = nullptr;
        return false;
    }

    CloseHandle(pi.hThread);
    m_process = pi.hProcess;
    m_running = true;
    log(QStringLiteral("TRT：已启动超分子进程（%1 起）").arg(startSeconds, 0, 'f', 2));
    return true;
}

void TrtStream::stop()
{
    if (m_process)
    {
        TerminateProcess(m_process, 0);
        CloseHandle(m_process);
        m_process = nullptr;
    }
    if (m_readPipe)
    {
        CloseHandle(m_readPipe);
        m_readPipe = nullptr;
    }
    if (m_writePipe)
    {
        CloseHandle(m_writePipe);
        m_writePipe = nullptr;
    }
    m_running = false;
}

long long TrtStream::read(char* buf, unsigned long long nbytes)
{
    if (!m_readPipe)
    {
        return 0;
    }
    DWORD got = 0;
    if (!ReadFile(m_readPipe, buf, static_cast<DWORD>(nbytes), &got, nullptr))
    {
        m_running = false;
        return 0;
    }
    return static_cast<long long>(got);
}
