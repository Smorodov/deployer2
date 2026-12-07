#include "fuzzy_stream_matcher.hpp"
#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>

namespace {
struct StreamUnit { unsigned value; size_t offset; size_t length; };
class Utf8StreamDecoder {
public:
    explicit Utf8StreamDecoder(std::istream& in) : in_(in) {}
    bool next(StreamUnit& out) {
        int first = take();
        if (first == EOF) return false;
        const unsigned char c = static_cast<unsigned char>(first);
        unsigned value = c; size_t length = 1;
        if ((c & 0xE0) == 0xC0) { length = 2; value = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { length = 3; value = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { length = 4; value = c & 0x07; }
        std::vector<unsigned char> tail;
        bool valid = length > 1;
        for (size_t i = 1; i < length && valid; ++i) {
            int n = take();
            if (n == EOF) { valid = false; break; }
            const auto b = static_cast<unsigned char>(n);
            if ((b & 0xC0) != 0x80) { putBack(b); valid = false; break; }
            tail.push_back(b); value = (value << 6) | (b & 0x3F);
        }
        if (valid && ((length == 2 && value < 0x80) || (length == 3 && value < 0x800) ||
            (length == 4 && value < 0x10000) || value > 0x10FFFF ||
            (value >= 0xD800 && value <= 0xDFFF))) valid = false;
        if (!valid) {
            for (auto it = tail.rbegin(); it != tail.rend(); ++it) putBack(*it);
            value = c; length = 1;
        }
        out = {value, offset_, length}; offset_ += length; return true;
    }
private:
    int take() { if (!push_.empty()) { int c = push_.front(); push_.pop_front(); return c; } return in_.get(); }
    void putBack(unsigned char c) { push_.push_front(c); }
    std::istream& in_; std::deque<unsigned char> push_; size_t offset_ = 0;
};

size_t boundedDistance(const std::vector<unsigned>& a, size_t aLength,
                       const std::vector<unsigned>& b, size_t limit,
                       std::vector<size_t>& prev, std::vector<size_t>& cur) {
    const size_t cap = limit + 1;
    if (aLength > b.size() + limit || b.size() > aLength + limit) return cap;
    std::fill(prev.begin(), prev.end(), cap); std::fill(cur.begin(), cur.end(), cap);
    for (size_t j=0; j<=std::min(b.size(),limit); ++j) prev[j]=j;
    for (size_t i=1; i<=aLength; ++i) {
        std::fill(cur.begin(),cur.end(),cap); if (i<=limit) cur[0]=i;
        const size_t first=i>limit?i-limit:1, last=std::min(b.size(),i+limit);
        size_t row=cur[0];
        for(size_t j=first;j<=last;++j){
            cur[j]=std::min({prev[j]+1,cur[j-1]+1,prev[j-1]+(a[i-1]==b[j-1]?0u:1u)});
            row=std::min(row,cur[j]);
        }
        if (row > limit) return cap;
        prev.swap(cur);
    }
    return prev[b.size()];
}
}

bool streamFuzzyCandidates(std::istream& input, const std::string& search,
                           float threshold, FuzzyCandidateSorter& sorter,
                           std::string& error) {
    const auto searchUnits = decodeUtf8Units(search);
    if (searchUnits.empty()) return true;
    std::vector<unsigned> needle; needle.reserve(searchUnits.size());
    for (const auto& u : searchUnits) needle.push_back(u.value);
    const double normalized = static_cast<double>(std::max(0.0f,std::min(1.0f,threshold)));
    const size_t maxErrors=static_cast<size_t>(std::floor(normalized * static_cast<double>(needle.size())));
    const size_t minLength=needle.size()>maxErrors?needle.size()-maxErrors:1;
    const size_t maxLength=needle.size()+maxErrors;
    std::vector<size_t> prev(needle.size()+1),cur(needle.size()+1);
    std::vector<unsigned> candidate;
    candidate.reserve(maxLength);
    Utf8StreamDecoder decoder(input); std::deque<StreamUnit> window; bool eof=false;
    auto fill=[&](){
        while(!eof && window.size()<maxLength){
            StreamUnit u{};
            if(decoder.next(u)) window.push_back(u);
            else eof=true;
        }
    };
    while(true) {
        fill();
        if (input.bad()) { error="I/O error while reading fuzzy input stream"; return false; }
        if(window.empty()) break;
        const size_t upper=std::min(window.size(),maxLength);
        BuiltinFuzzyMatch best;
        candidate.clear();
        for(size_t i=0;i<upper;++i) candidate.push_back(window[i].value);
        for(size_t len=minLength;len<=upper;++len){
            const size_t allowed=static_cast<size_t>(std::floor(normalized*static_cast<double>(std::max(needle.size(),len))));
            const size_t errors=boundedDistance(candidate,len,needle,allowed,prev,cur);
            if(errors>allowed)continue;
            const double score=static_cast<double>(errors)/static_cast<double>(std::max(needle.size(),len));
            if(score<=threshold && (!best.found || score<best.score)){
                best.found=true;best.score=score;best.byteStart=window.front().offset;
                const auto& last=window[len-1];best.byteLength=last.offset+last.length-window.front().offset;
            }
        }
        if(best.found && !sorter.add(best)){error=sorter.error();return false;}
        window.pop_front();
        if (input.bad()) { error="I/O error while reading fuzzy input stream"; return false; }
    }
    return true;
}
