#ifndef __M_FMT_H__
#define __M_FMT_H__

#include"m_util.hpp"
#include"m_msg.hpp"
#include"m_level.hpp"
#include<memory>
#include<vector>
#include<tuple>
#include<cctype>

namespace mylog{
    class FormItem
    {
        public:
        using ptr=std::shared_ptr<FormItem>;
        virtual  ~FormItem()=default;
        virtual void format(std::ostream&os,const LogMsg&msg)=0;
    };
    class MsgFormatItem:public FormItem{
       public:
       MsgFormatItem(const std::string &str=" "){}
       virtual void format(std::ostream&os,const LogMsg&msg)
       {
        os<<msg._payload;
       }
    };
    class LevelFormatItem:public FormItem{
        public:
        LevelFormatItem(const std::string&str=" "){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<LogLevel::toString(msg._level);
        }
    };
    class NameFormatItem:public FormItem{
        public:
        NameFormatItem(const std::string&str=" "){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<msg._name;
        }
    };
    class ThreadFormatItem:public FormItem{
        public:
        ThreadFormatItem(const std::string&str=" "){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<msg._tid;
        }
    };
    class TimeFormatItem:public FormItem{
        private:
        std::string _format;
        public:
        TimeFormatItem(const std::string&format="%H:%M:%S"):_format(format)
        {
            if(_format.empty())
            {
                _format="%H:%M:%S";
            }
        }
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            time_t t=msg._ctime;
            struct tm lt;
            if(!util::date::localtime(t,lt))
            {
                os<<"invalid-time";
                return;
            }
            char tmp[128];
            strftime(tmp,127,_format.c_str(),&lt);
            os<<tmp;
        }
    };
     class LineFormatItem:public FormItem{
        public:
        LineFormatItem(const std::string&str=" "){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<msg._line;
        }
    };
     class FileFormatItem:public FormItem{
        public:
        FileFormatItem(const std::string&str=" "){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<msg._file;
        }
    };
     class TabFormatItem:public FormItem
     {
        public:
        TabFormatItem(const std::string &str=""){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<'\t';
        }
     };
     class NLineFormatItem:public FormItem
     {
        public:
        NLineFormatItem(const std::string&str=" "){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<std::endl;
        }
     };
     class OtherFormatItem:public FormItem
     {
        private:
        std::string _str;
        public:
        OtherFormatItem(const std::string&str=""):_str(str){}
        virtual void format(std::ostream&os,const LogMsg&msg)
        {
            os<<_str;
        }
     };
     class Formatter
     {
        public:
        using ptr=std::shared_ptr<Formatter>;
        Formatter(const std::string &pattern="[%d{%H:%M:%S}][%t][%p][%c][%f:%l]%m%n"):
        _pattern(pattern)
        {
            assert(parsePattern());
        }
        const std::string pattern(){return _pattern;}
        std::string format(const LogMsg&msg)
        {
            std::stringstream ss;
            for(auto &it:_items)
            {
                it->format(ss,msg);
            }
            return ss.str();
        }
        std::ostream& format(std::ostream&os,const LogMsg&msg)
        {
            for(auto &it:_items)
            {
                it->format(os,msg);
            }
            return os;
        } 
        FormItem::ptr creatItem(const std::string&fc,const std::string&subfmt)
        {
          if(fc=="m")return FormItem::ptr(new MsgFormatItem(subfmt));
          if(fc=="p")return FormItem::ptr(new LevelFormatItem(subfmt));
          if(fc=="c")return FormItem::ptr(new NameFormatItem(subfmt));
          if(fc=="t")return FormItem::ptr(new ThreadFormatItem(subfmt));
          if(fc=="d")return FormItem::ptr(new TimeFormatItem(subfmt));
          if(fc=="l")return FormItem::ptr(new LineFormatItem(subfmt));
          if(fc=="f")return FormItem::ptr(new FileFormatItem(subfmt));
                    if(fc=="T")return FormItem::ptr(new TabFormatItem(subfmt));
                    if(fc=="n")return FormItem::ptr(new NLineFormatItem(subfmt));
                    return FormItem::ptr();
        }
        bool parsePattern(){
            // tuple: format-key / sub-format / token-type(0 literal, 1 formatter)
            std::vector<std::tuple<std::string,std::string,int>>arry;
            std::string format_key;
            std::string format_val;
            std::string string_row;
            bool sub_format_error=false;
            int pos=0;
            while(pos<_pattern.size())
            {
                if(_pattern[pos]!='%')
                {
                    string_row.append(1,_pattern[pos++]);
                    continue;
                }
                if(pos+1<_pattern.size()&&_pattern[pos+1]=='%')
               {
                string_row.append(1,'%');
                pos+=2;
                continue;
               }
               if(string_row.empty()==false)
               {
                arry.push_back(std::make_tuple(string_row,"",0));
                string_row.clear();
               }
               pos+=1;
               if(pos<_pattern.size()&&std::isalpha(static_cast<unsigned char>(_pattern[pos])))
               {
                format_key=_pattern[pos];
               }else
               {
                std::cout<<&_pattern[pos-1]<<"postion is invaliad"<<std::endl;
                return false;
               }
               pos+=1;
               if(pos<_pattern.size()&&_pattern[pos]=='{')
               {
                sub_format_error=true;
                pos+=1;
                while(pos<_pattern.size()){
                    if(_pattern[pos]=='}')
                    {
                        sub_format_error=false;
                        pos+=1;
                        break;
                    }
                    format_val.append(1,_pattern[pos++]);
                }
               }
               arry.push_back(std::make_tuple(format_key,format_val,1));
               format_val.clear();
               format_key.clear();
            }
            if(sub_format_error)
            {
                std::cout<<"pattern parse error:sub format is not end"<<std::endl;
                return false;
             }
                 if(string_row.empty()==false)
             {
                arry.push_back(std::make_tuple(string_row,"",0));
             }
             if(format_key.empty()==false)
             {
                arry.push_back(std::make_tuple(format_key,format_val,1));
             }
             for(auto &it:arry)
             {
                if(std::get<2>(it)==0)
                {
                    FormItem::ptr fi(new OtherFormatItem(std::get<0>(it)));
                    _items.push_back(fi);
                }else
                {
                    FormItem::ptr fi=creatItem(std::get<0>(it),std::get<1>(it));
                
                if(fi.get()==nullptr)
                {
                    std::cout<<"not found format item for "<<std::get<0>(it)<<std::endl;
                    return false;
                }
                _items.push_back(fi);
            }
             }
             return true;
        }
         private:
            std::string _pattern;
            std::vector<FormItem::ptr> _items;
        }; 
     }
#endif 