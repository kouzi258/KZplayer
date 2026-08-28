#ifndef __M_UTIL_H__
#define __M_UTIL_H__

#include<iostream>
#include<fstream>
#include<sstream>
#include<string>
#include<ctime>
#include<cassert>
#include<sys/stat.h>
#ifdef _WIN32
#include<direct.h>
#endif
namespace mylog{
    namespace util{
        class date{
            public:
            static size_t now(){return (size_t)time(nullptr);}
            static bool localtime(time_t t, struct tm& out)
            {
#ifdef _WIN32
                return localtime_s(&out,&t)==0;
#else
                struct tm* tmp=std::localtime(&t);
                if(tmp==nullptr)
                {
                    return false;
                }
                out=*tmp;
                return true;
#endif
            }
        };
        class File
        {
          public:
          static bool exists(const std::string&filename){
            struct stat st;
            return stat(filename.c_str(),&st)==0;
          }
          static std::string path(const std::string& name)
          {
            if(name.empty())return ".";
            size_t pos=name.find_last_of("/\\");
        if(pos==std::string::npos)return ".";
        return name.substr(0,pos+1);
        }
        static void create_directory(const std::string &path)
        {
            if(path.empty())return;
            if(exists(path))return;
            size_t pos,idx=0;
            while(idx<path.size())
            {
                pos=path.find_first_of("/\\",idx);
                if(pos==std::string::npos){
                    make_dir(path);
                    return ;
                }
                if(pos==idx){idx=pos+1;continue;}
                std::string subdir =path.substr(0,pos);
                if(subdir=="."||subdir=="..")
                {
                    idx=pos+1;
                    continue;
                }
                if(exists(subdir))
                {
                    idx=pos+1;continue;
                }
                make_dir(subdir);
                idx=pos+1;
            }
        }
        private:
        static void make_dir(const std::string& path)
        {
#ifdef _WIN32
            _mkdir(path.c_str());
#else
            mkdir(path.c_str(),0755);
#endif
        }
        };
    }
}
#endif // __M_UTIL_H__