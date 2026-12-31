import re
S='apps/shared/media/src/coded_stream.cpp'
def make(src):
    out={}
    m=src.index('void merge('); i=src.index('std::expected<Ac3Index, io::ScanError> index_ac3(')
    e=src.index('\n}\n',i)+3; me=src.index('\n}\n',m)+3
    out['merge not inlined']=src[:m]+'__declspec(noinline) '+src[m:]
    out['merge not optimised']=src[:m]+'#pragma optimize("", off)\n'+src[m:me]+'#pragma optimize("", on)\n'+src[me:]
    out['index_ac3 not optimised']=src[:i]+'#pragma optimize("", off)\n'+src[i:e]+'#pragma optimize("", on)\n'+src[e:]
    out['insert a named value']=src.replace('index.programmes.insert(index.programmes.begin() + at, ProgrammeUnits{});','ProgrammeUnits none; index.programmes.insert(index.programmes.begin() + at, std::move(none));')
    out['emplace']=src.replace('index.programmes.insert(index.programmes.begin() + at, ProgrammeUnits{});','index.programmes.emplace(index.programmes.begin() + at);')
    body=src[i:e]
    f=body.replace('std::expected<Ac3Index, io::ScanError> index_ac3(StreamWindow& stream)','std::expected<void, io::ScanError> fill_index_x(StreamWindow& stream, Ac3Index& index)').replace('    Ac3Index index;\n','').replace('    return index;\n','    return {};\n')
    split=f+'''std::expected<Ac3Index, io::ScanError> index_ac3(StreamWindow& stream) {
    std::expected<Ac3Index, io::ScanError> index;
    if (const auto filled = fill_index_x(stream, *index); !filled) {
        index = std::unexpected(filled.error());
    }
    return index;
}
'''
    out['filled by a second function']=src[:i]+split+src[e:]
    out['refusal without the conditional']=re.sub(r'return std::unexpected\(\s*scanned \|\|.*?;\n','if (!scanned && scanned.error() != io::ScanError::kTruncated) { return std::unexpected(scanned.error()); }\n return std::unexpected(read);\n',src,flags=re.S)
    for k,v in out.items(): assert v!=src,k
    return out
