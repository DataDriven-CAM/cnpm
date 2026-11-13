#pragma once

#include <filesystem>
static std::string sslCertificationLocation{};
static std::string username{};
static std::string passphrase{};

#define UNUSED(x) (void)(x)

static std::filesystem::path resolve_self_path(const char* argv0) {
    std::filesystem::path p(argv0);

    // Case 1: Invoked with a path (e.g., "./cnpm", "../build/cnpm", "/usr/local/bin/cnpm")
    if (p.has_parent_path()) {
        return std::filesystem::weakly_canonical(p);
    }

    // Case 2: Invoked by bare name ("cnpm") via PATH -> search PATH once at startup
    if (const char* path_env = std::getenv("PATH")) {
        std::stringstream ss(path_env);
        std::string dir;
        while (std::getline(ss, dir, ':')) { // Use ';' on _WIN32
            auto candidate = std::filesystem::path(dir) / p;
            std::error_code ec;
            if (std::filesystem::is_regular_file(candidate, ec)) {
                return std::filesystem::weakly_canonical(candidate, ec);
            }
        }
    }

    return std::filesystem::weakly_canonical(p);
};

static void replace(std::string& s, std::string ov, std::string nv){

    std::vector<size_t> positions;
    size_t previousOffset=s.length()-ov.length();
    size_t offset=s.length()-1;
    while((offset=s.rfind(ov, previousOffset))!=std::string::npos){
        positions.insert(positions.begin(), offset);
        previousOffset=offset-ov.length();
    }
    if(positions.empty())return;
    std::cout<<"positions "<<positions.size()<<std::endl;
    bool enlarging=nv.size()>ov.size();
    size_t delta=(enlarging) ? nv.size()-ov.size() : ov.size()-nv.size();
    size_t originalLength=s.size();
    size_t newLength=(enlarging) ? originalLength+positions.size()*delta : originalLength-positions.size()*delta;;
    if(enlarging){
        s.resize(newLength);
        size_t positionIndex=positions.size()-1;
        size_t marchingIndex=newLength-1;
        std::cout<<"positionIndex "<<positionIndex<<" "<<marchingIndex<<std::endl;
        for(size_t index=originalLength;(index--)>positions[0];){
            if(index<positions[positionIndex]){
                if(positionIndex>0)positionIndex--;
            }
            if(index>=positions[positionIndex] && index<positions[positionIndex]+ov.size()){
                for(size_t newValueIndex=nv.size();(newValueIndex--)>0;){
                    s.at(marchingIndex--)=nv.at(newValueIndex);
                }
                index-=ov.size();
            }
            else
                s.at(marchingIndex--)=s.at(index);
            std::cout<<s<<std::endl;
        }
    }
    if(!enlarging){
        size_t positionIndex=0;
        size_t marchingIndex=positions[0];
        for(size_t index=positions[0];index<originalLength;index++){
            if(index>positions[positionIndex]+ov.size()){
                if(positionIndex<positions.size()-1)positionIndex++;
            }
            if(index>=positions[positionIndex] && index<positions[positionIndex]+ov.size()){
                for(size_t newValueIndex=0;newValueIndex<nv.size();newValueIndex++){
                    s.at(marchingIndex++)=nv.at(newValueIndex);
                }
                index+=(ov.size()-1);
            }
            else
                s.at(marchingIndex++)=s.at(index);
        }
        s.resize(newLength);
    }
};

void print_exception(const std::exception& e, int level =  0)
{
    std::cerr << std::string(level, ' ') << "exception: " << e.what() << '\n';
    try {
        std::rethrow_if_nested(e);
    } catch(const std::exception& e) {
        print_exception(e, level+1);
    } catch(...) {}
}
