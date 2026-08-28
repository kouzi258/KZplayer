#ifndef __M_MYLOG_H__
#define __M_MYLOG_H__
#include"m_log_manager.hpp"

#if defined(_WIN32)
#  if defined(MYLOG_BUILD_DLL)
#    define MYLOG_API __declspec(dllexport)
#  elif defined(MYLOG_USE_DLL)
#    define MYLOG_API __declspec(dllimport)
#  else
#    define MYLOG_API
#  endif
#else
#  define MYLOG_API
#endif

namespace mylog
{
    MYLOG_API Logger::ptr getLogger(const std::string&name);
    MYLOG_API Logger::ptr rootLogger();

    #define LOG_DEBUG(logger, fmt, ...) (logger)->debug(__FILE__, __LINE__, fmt, ##__VA_ARGS__)
    #define LOG_INFO(logger, fmt, ...) (logger)->info(__FILE__, __LINE__, fmt, ##__VA_ARGS__)
    #define LOG_WARN(logger, fmt, ...) (logger)->warn(__FILE__, __LINE__, fmt, ##__VA_ARGS__)
    #define LOG_ERROR(logger, fmt, ...) (logger)->error(__FILE__, __LINE__, fmt, ##__VA_ARGS__)
    #define LOG_FATAL(logger, fmt, ...) (logger)->fatal(__FILE__, __LINE__, fmt, ##__VA_ARGS__)

    #define LOGD(fmt, ...) LOG_DEBUG(mylog::rootLogger(), fmt, ##__VA_ARGS__)
    #define LOGI(fmt, ...) LOG_INFO(mylog::rootLogger(), fmt, ##__VA_ARGS__)
    #define LOGW(fmt, ...) LOG_WARN(mylog::rootLogger(), fmt, ##__VA_ARGS__)
    #define LOGE(fmt, ...) LOG_ERROR(mylog::rootLogger(), fmt, ##__VA_ARGS__)
    #define LOGF(fmt, ...) LOG_FATAL(mylog::rootLogger(), fmt, ##__VA_ARGS__)
}
#endif