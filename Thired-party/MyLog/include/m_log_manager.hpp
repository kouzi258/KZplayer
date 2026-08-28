#ifndef _M_LOG_MANAHER_H_
#define _M_LOG_MANAHER_H_
#include"m_log.hpp"
namespace mylog
{
    class LoggerManager{
        private:std::mutex _mutex;
        Logger::ptr _root_logger;
        std::unordered_map<std::string,Logger::ptr>_loggers;
        private:
        LoggerManager(){
          std::unique_ptr<LocalLoggerBuilder>slb(new LocalLoggerBuilder());
          slb->buildLoggerName("root");
         _root_logger=slb->build();
         _loggers.insert(std::make_pair("root",_root_logger));
        }
        LoggerManager(const LoggerManager&)=delete;
        LoggerManager&operator=(const LoggerManager&)=delete;
        public:
        static LoggerManager& getInstance(){
            static LoggerManager lm;
            return lm;
        }
        bool hasLogger(const std::string&name)
        {
            std::unique_lock<std::mutex>lock(_mutex);
            auto it=_loggers.find(name);
            if(it==_loggers.end())
            {
                return false;
            }
            return true;
        }
    
    void addLogger(const std::string &name,const Logger::ptr logger)
    {
        std::unique_lock<std::mutex>lock(_mutex);
        _loggers.insert(std::make_pair(name,logger));
    }
    Logger::ptr getLogger(const std::string&name)
    {
        std::unique_lock<std::mutex>lock(_mutex);
        auto it=_loggers.find(name);
        if(it==_loggers.end())
        {
            return Logger::ptr();
        }
        return it->second;
    }
    Logger::ptr rootLogger(){
        std::unique_lock<std::mutex>lock(_mutex);
        return _root_logger;
    }
    
};
class GlobalLoggerBuilder:public Logger::Builder{
    public:
    virtual Logger::ptr build(){
        if(_logger_name.empty())
        {
            std::cout<<"logger name is empty"<<std::endl;
            abort();
        }
    assert(LoggerManager::getInstance().hasLogger(_logger_name)==false);
    if(_formatter.get()==nullptr)
    {
     std::cout<<"this logger:"<<_logger_name;
     std::cout<<" logger formatter is null. The default pattern is"<<"%d{%Y-%m-%d %H:%M:%S} %p %c %f:%l %m%n"<<std::endl;
     _formatter=std::make_shared<Formatter>();
    }
    if(_sinks.empty())
    {
        std::cout<<"this logger:"<<_logger_name<<" has no sink"<<std::endl;
        _sinks.push_back(std::make_shared<StdoutSink>());
    }
    Logger::ptr lp;
    if(_logger_type==Logger::Type::LOGGER_ASYNC)
    {
        lp=std::make_shared<AsyncLogger>(_logger_name,_formatter,_sinks,_level);
    }else
    {
     lp=std::make_shared<SyncLogger>(_logger_name,_formatter,_sinks,_level);
    }
    LoggerManager::getInstance().addLogger(_logger_name,lp);
    return lp;
}
};
}
#endif 