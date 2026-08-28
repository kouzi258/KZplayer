#ifndef __M_LOG_H__
#define __M_LOG_H__
#include"m_util.hpp"
#include"m_msg.hpp"
#include"m_fmt.hpp"
#include"m_sink.hpp"
#include"m_level.hpp"
#include"m_loop.hpp"
#include<vector>
#include<list>
#include<atomic>
#include<unordered_map>
#include<cstdarg>
#include<cstdio>
#include<cstdlib>
#include<type_traits>
namespace mylog{
    class Logger{
        public:
        enum class Type{
            LOGGER_SYNC=0,
            LOGGER_ASYNC
        };
        using ptr=std::shared_ptr<Logger>;
        Logger(const std::string &name,
               Formatter::ptr fmt,
            std::vector<LogSink::ptr>&sinks,
            LogLevel::value level =LogLevel::value::DEBUG):
            _name(name),
            _level(level),
            _formatter(fmt),
            _sinks(sinks.begin(),sinks.end())
            {}
            std::string loggerName()const{return _name;}
            LogLevel::value loggerLevel()const{return _level;}
            void debug(const char*file,size_t line,const char*fmt,...)
            {
                if(shouldLog(LogLevel::value::DEBUG)==false)
                {
                    return ;
                }
                va_list args;
                va_start(args,fmt);
                log(LogLevel::value::DEBUG,file,line,fmt,args);
                va_end(args);
            }
            void info(const char*file,size_t line,const char*fmt,...)
            {
                if(shouldLog(LogLevel::value::INFO)==false)
                {
                    return ;
                }
                va_list args;
                va_start(args,fmt);
                log(LogLevel::value::INFO,file,line,fmt,args);
                va_end(args);
            }
            void warn(const char*file,size_t line,const char*fmt,...)
            {
                if(shouldLog(LogLevel::value::WARN)==false)
                {
                    return ;
                }
                va_list args;
                va_start(args,fmt);
                log(LogLevel::value::WARN,file,line,fmt,args);
                va_end(args);
            }
            void error(const char*file,size_t line,const char* fmt,...)
            {
                if(shouldLog(LogLevel::value::ERROR)==false)
                {
                    return ;
                }
                va_list args;
                va_start(args,fmt);
                log(LogLevel::value::ERROR,file,line,fmt,args);
                va_end(args);
            }
            void fatal(const char*file,size_t line,const char*fmt,...)
            {
                if(shouldLog(LogLevel::value::FATAL)==false)
                {
                    return ;
                }
                va_list args;
                va_start(args,fmt);
                log(LogLevel::value::FATAL,file,line,fmt,args);
                va_end(args);
            }
            public:
            class Builder{
                public:
                using ptr=std::shared_ptr<Builder>;
                Builder():_level(LogLevel::value::DEBUG),_logger_type(Logger::Type::LOGGER_SYNC)
                {}
                void buildLoggerName(const std::string&name){_logger_name=name;}
                void buildLoggerType(Logger::Type type){_logger_type=type;}
                void buildLoggerLevel(LogLevel::value level){_level=level;}
                void buildFormatter(Formatter::ptr fmt){_formatter=fmt;}
                template<typename SinkType,typename... Args>
                void buildSink(Args&&...args)
                {
                     auto sink=SinkFactory::create<SinkType>(std::forward<Args>(args)...);
                     _sinks.push_back(sink);
                }
                    void buildFormatter(const std::shared_ptr<Formatter>& fmt) {
                    _formatter = fmt;
                            }

                void buildFormatter(const std::string& pattern) {
                    _formatter = std::make_shared<Formatter>(pattern);
                                                                         }

                void buildFormatter(const char* pattern) {
                _formatter = std::make_shared<Formatter>(pattern ? pattern : "");}
                virtual Logger::ptr build()=0;
                protected:
                Logger::Type _logger_type;
                std::string _logger_name;
                LogLevel::value _level;
                Formatter::ptr _formatter;
                std::vector<LogSink::ptr> _sinks;

            };
            protected:
            std::mutex _mutex;
            std::string _name;
            Formatter::ptr _formatter;
            std::atomic<LogLevel::value> _level;
            std::vector<LogSink::ptr>_sinks;

            protected:
            bool shouldLog(LogLevel::value level){return level>=_level.load();}
            void log(LogLevel::value level,const char*file,size_t line,const char*fmt,va_list args)
            {
                // Use a two-pass vsnprintf to build a portable formatted message.
                std::string msg;
                va_list args_copy;
                va_copy(args_copy,args);
                int len=std::vsnprintf(nullptr,0,fmt,args_copy);
                va_end(args_copy);
                if(len<0)
                {
                    msg="format log message error";
                }
                else{
                    std::vector<char> buf(static_cast<size_t>(len)+1,0);
                    std::vsnprintf(buf.data(),buf.size(),fmt,args);
                    msg.assign(buf.data(),static_cast<size_t>(len));
                }
                LogMsg lm(_name,file,line,std::move(msg),level);
                std::stringstream ss;
                _formatter->format(ss,lm);
                logIt(std::move(ss.str()));
            }
            virtual void logIt(const std::string &msg)=0;

    };
class AsyncLogger:public Logger{
    public:
        using ptr=std::shared_ptr<AsyncLogger>;
        AsyncLogger(const std::string &name,
            Formatter::ptr fmt,
            std::vector<LogSink::ptr>&sinks,
            LogLevel::value level =LogLevel::value::DEBUG):
            Logger(name,fmt,sinks,level),
            _looper(std::make_shared<AsyncLooper>(std::bind(&AsyncLogger::realLog,this,std::placeholders::_1)))
            {
                std::cout<<LogLevel::toString(level)<<"AsyncLogger:"<<name<<"Creat successful...\n";
            }
            protected:
            virtual void log(const std::string&msg)
            {
                _looper->push(msg);
            }
            void realLog(Buffer&msg)
            {
                if(_sinks.empty()){return ;}
                for(auto &it:_sinks)
                {
                    it->log(msg.begin(),msg.readAbleSize());
                }
            }
        protected:
        void logIt(const std::string& msg) override {
        _looper->push(msg);
    }
        AsyncLooper::ptr _looper;

};
class SyncLogger:public Logger{
    public:
        using ptr=std::shared_ptr<SyncLogger>;
        SyncLogger(const std::string &name,
            Formatter::ptr fmt,
            std::vector<LogSink::ptr>&sinks,
            LogLevel::value level=LogLevel::value::DEBUG):
            Logger(name,fmt,sinks,level)
            {
                std::cout<<LogLevel::toString(level)<<" logger "<<name<<" created"<<std::endl;
            }
        private:
        virtual void logIt(const std::string&msg)
        {
           std::unique_lock<std::mutex>lock(_mutex);
           if(_sinks.empty()){return;}
           for(auto &it:_sinks)
           {
            it->log(msg.c_str(),msg.size());
           }
        }

};
        class LocalLoggerBuilder:public Logger::Builder{
            public:
            virtual Logger::ptr build()
            {
                if(_logger_name.empty())
                {
                    std::cout<<"logger name is empty"<<std::endl;
                    abort();
                }
                if(_formatter.get()==nullptr)
                {
                    std::cout<<"logger formatter"<<_logger_name<<" is null. The default pattern is"<<"%d{%Y-%m-%d %H:%M:%S} %p %c %f:%l %m%n"<<std::endl;
                    _formatter=std::make_shared<Formatter>();
                }
                if(_sinks.empty())
                {
                    std::cout<<"logger "<<_logger_name<<" has no sink"<<std::endl;
                    _sinks.push_back(std::make_shared<StdoutSink>());
                }
                Logger::ptr lp;
                if(_logger_type==Logger::Type::LOGGER_ASYNC)
                {
                    lp=std::make_shared<AsyncLogger>(_logger_name,_formatter,_sinks,_level);
                }
                else
                {
                    lp=std::make_shared<SyncLogger>(_logger_name,_formatter,_sinks,_level);

                }
                return lp;
            }
        };
}
#endif
