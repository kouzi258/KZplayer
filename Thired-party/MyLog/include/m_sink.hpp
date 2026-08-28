#ifndef __M_SINK_H__
#define __M_SINK_H__
#include"m_util.hpp"
#include"m_msg.hpp"
#include"m_fmt.hpp"
#include"m_level.hpp"
#include<memory>
#include<mutex>
#include<assert.h>
#include<fstream>
namespace mylog
{
    namespace detail
    {
        inline bool shouldWriteUtf8Bom(const std::string& filename)
        {
            std::ifstream probe(filename, std::ios::binary | std::ios::ate);
            return !probe.is_open() || probe.tellg() == 0;
        }

        inline void writeUtf8Bom(std::ostream& os)
        {
            static const unsigned char bom[] = {0xEF, 0xBB, 0xBF};
            os.write(reinterpret_cast<const char*>(bom), sizeof(bom));
        }
    }

    class LogSink
    {
        public:
        using ptr=std::shared_ptr<LogSink>;
        virtual ~LogSink(){}
        LogSink(){}
        virtual void log(const char*data,size_t len)=0;
        
    };
    class StdoutSink:public LogSink
    {
        public:
        using ptr=std::shared_ptr<StdoutSink>;
        StdoutSink()=default;
        void log(const char*data,size_t len)
        {
            std::cout.write(data,len);
        }
    };
    class FileSink :public LogSink
    {
        public:
        using ptr=std::shared_ptr<FileSink>;
        FileSink(const std::string &filename):_filename(filename){
        util::File::create_directory(util::File::path(filename));
        _ofs.open(filename,std::ios::binary|std::ios::app);
        assert(_ofs.is_open());
        if (detail::shouldWriteUtf8Bom(filename))
        {
            detail::writeUtf8Bom(_ofs);
        }
        }
        const std::string &file(){return _filename;}
        void log(const char*data,size_t len)
        {
            _ofs.write((const char*)data,len);
            if(!_ofs.good())
            {
                std::cerr<<"FileSink write error"<<std::endl;
            }
        }
        private:
        std::string _filename;
        std::ofstream _ofs;
    };
    class RollSink:public LogSink{
        public:
        using ptr=std::shared_ptr<RollSink>;
        RollSink(const std::string&basename,size_t max_fsize):
        _basename(basename),_max_fsize(max_fsize),_cur_fsize(0){
            util::File::create_directory(util::File::path(basename));
        }
        void log(const char*data,size_t len)
        {
            initLogFile();
            _ofs.write(data,len);
            if(!_ofs.good())
            {
                std::cout<<"RollSink write error"<<std::endl;
            }
            _cur_fsize+=len;
        }
        private:
        void initLogFile(){
            if(_ofs.is_open()==false||_cur_fsize>=_max_fsize)
            {
                _ofs.close();
                std::string name=createFilename();
                _ofs.open(name,std::ios::binary | std::ios::app);
                assert(_ofs.is_open());
                _cur_fsize=0;
                if (detail::shouldWriteUtf8Bom(name))
                {
                    detail::writeUtf8Bom(_ofs);
                    _cur_fsize = 3;
                }
                return;
            }
            return ;
        }
        std::string createFilename()
        {
            time_t t=time(nullptr);
            struct tm lt;
            if(!util::date::localtime(t,lt))
            {
                return _basename + "fallback.log";
            }
            std::stringstream ss;
            ss<< _basename;
            ss<<lt.tm_year+1900;
            ss<<lt.tm_mon+1;
            ss<<lt.tm_mday;
            ss<<lt.tm_hour;
            ss<<lt.tm_min;
            ss<<lt.tm_sec;
            ss<<".log";
            return ss.str();

        }
        private:
        std::string _basename;
        std::ofstream _ofs;
        size_t _max_fsize;
        size_t _cur_fsize;
    };
    class SinkFactory{
        public:
        template<typename SinkType,typename ...Args>
        static LogSink::ptr create(Args && ...args)
        {
            return std::make_shared<SinkType>(std::forward<Args>(args)...);
        }
    };
}
#endif