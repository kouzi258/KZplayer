#ifndef __M_MSG_H__
#define __M_MSG_H__
#include"m_util.hpp"
#include"m_level.hpp"
#include<thread>
#include<memory>
namespace mylog{
    struct LogMsg{
        using ptr=std::shared_ptr<LogMsg>;
        size_t _line;//日志行号
        size_t _ctime;//日志时间
        std::thread::id _tid;//线程id
        std::string _name;//日志器名称
        std::string _file;//日志文件
        std::string _payload;//日志内容
        LogLevel::value _level;//日志级别
        LogMsg(){}
        LogMsg( std::string name,
        std::string file,
        size_t line,
        std::string payload,
        LogLevel::value level):
        _name(name),
        _file(file),
        _payload(payload),
        _level(level),
        _line(line),
        _ctime(util::date::now()),
        _tid(std::this_thread::get_id()){}
        
    };
}

#endif 