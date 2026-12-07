#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

static bool readFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { std::cerr << "ERROR: cannot open file: " << path << '\n'; return false; }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB && static_cast<unsigned char>(out[2]) == 0xBF)
        out.erase(0, 3);
    return true;
}
static bool validUtf8(const std::string& s) {
    for (size_t i=0; i<s.size();) {
        unsigned char c=static_cast<unsigned char>(s[i]);
        if (c<0x80) { ++i; continue; }
        size_t n=0; uint32_t cp=0;
        if ((c&0xE0)==0xC0) { n=2; cp=c&0x1F; }
        else if ((c&0xF0)==0xE0) { n=3; cp=c&0x0F; }
        else if ((c&0xF8)==0xF0) { n=4; cp=c&0x07; }
        else return false;
        if (i+n>s.size()) return false;
        for (size_t j=1;j<n;++j) { unsigned char d=static_cast<unsigned char>(s[i+j]); if ((d&0xC0)!=0x80) return false; cp=(cp<<6)|(d&0x3F); }
        if ((n==2&&cp<0x80)||(n==3&&cp<0x800)||(n==4&&cp<0x10000)||cp>0x10FFFF||(cp>=0xD800&&cp<=0xDFFF)) return false;
        i+=n;
    }
    return true;
}
static std::string normalizeEol(std::string s) {
    std::string out; out.reserve(s.size());
    for (size_t i=0;i<s.size();++i) { if (s[i]=='\r') { if (i+1<s.size()&&s[i+1]=='\n') ++i; out.push_back('\n'); } else out.push_back(s[i]); }
    return out;
}
static int fail(const std::string& message) { std::cerr << "FAIL: " << message << '\n'; return 1; }
int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: compare_files <equals|contains|not-contains|count|line-equals|equals-file|contains-lines-file|line-equals-file> <file> <value-or-expected-file> [count]\n";
        return 2;
    }
    const std::string mode=argv[1], path=argv[2], expectedArg=argv[3];
    std::string actual; if (!readFile(path,actual)) return 2;
    if (!validUtf8(actual)) return fail("file is not valid UTF-8: "+path);
    if (mode=="equals-file" || mode=="contains-lines-file" || mode=="line-equals-file") {
        std::string expectedFile;
        if (!readFile(expectedArg, expectedFile)) return 2;
        if (!validUtf8(expectedFile)) return fail("expected file is not valid UTF-8: "+expectedArg);
        const std::string normalizedActual=normalizeEol(actual);
        const std::string normalizedExpected=normalizeEol(expectedFile);
        if (mode=="equals-file")
            return normalizedActual==normalizedExpected ? 0 : fail("file content differs from expected file: "+path);
        if (mode=="line-equals-file") {
            std::string expectedLine=normalizedExpected;
            while (!expectedLine.empty() && expectedLine.back()=='\n') expectedLine.pop_back();
            size_t start=0;
            while (start<=normalizedActual.size()) {
                size_t end=normalizedActual.find('\n',start);
                if(end==std::string::npos) end=normalizedActual.size();
                if(normalizedActual.compare(start,end-start,expectedLine)==0) return 0;
                if(end==normalizedActual.size()) break;
                start=end+1;
            }
            return fail("expected complete line from file not found in: "+path);
        }
        size_t start=0;
        while (start<normalizedExpected.size()) {
            size_t end=normalizedExpected.find('\n',start);
            if(end==std::string::npos) end=normalizedExpected.size();
            std::string line=normalizedExpected.substr(start,end-start);
            if(!line.empty() && normalizedActual.find(line)==std::string::npos)
                return fail("expected text from file not found in: "+path+" (line "+line+")");
            start=(end==normalizedExpected.size()) ? normalizedExpected.size() : end+1;
        }
        return 0;
    }
    const std::string& expected=expectedArg;
    if (mode=="equals") return normalizeEol(actual)==normalizeEol(expected) ? 0 : fail("file content differs: "+path);
    if (mode=="contains") return actual.find(expected)!=std::string::npos ? 0 : fail("expected text not found in: "+path);
    if (mode=="not-contains") return actual.find(expected)==std::string::npos ? 0 : fail("unexpected text found in: "+path);
    if (mode=="count") {
        if(argc<5) return 2;
        size_t count=0,pos=0;
        while((pos=actual.find(expected,pos))!=std::string::npos){++count;pos+=expected.empty()?1:expected.size();}
        try { return count==static_cast<size_t>(std::stoull(argv[4])) ? 0 : fail("occurrence count differs in: "+path); }
        catch(...) { return 2; }
    }
    if (mode=="line-equals") {
        std::string normalized=normalizeEol(actual); size_t start=0;
        while(start<=normalized.size()) { size_t end=normalized.find('\n',start); if(end==std::string::npos) end=normalized.size(); if(normalized.compare(start,end-start,expected)==0) return 0; if(end==normalized.size()) break; start=end+1; }
        return fail("expected complete line not found in: "+path);
    }
    std::cerr << "Unknown comparison mode: " << mode << '\n'; return 2;
}
