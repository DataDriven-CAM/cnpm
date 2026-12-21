#include "CLI/App.hpp"
#include "CLI/Formatter.hpp"
#include "CLI/Config.hpp"

#include <stdlib.h>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <regex>
#include <filesystem>
#include <functional>
#include <regex>
#include <ranges>
#include <thread>
#include <execution>
#include <algorithm>
#include <iterator>

#include "cnpm.h"
#include "npm/Initialization.h"
#include "npm/Installation.h"
#include "npm/Addition.h"
#include "npm/Remodeler.h"
#include "npm/Removal.h"
#include "npm/Outdated.h"
#include "npm/Snap.h"
#include "io/json/Binder.h"

#include "npm/async/SubprocessSpawner.h"

#include <typeinfo>
#include <typeindex>

int main(int argc, char** argv, char **envp) {
    try{
        std::filesystem::path execPath=resolve_self_path(argv[0]);
        std::string home=(std::getenv("HOME")!=nullptr) ? std::getenv("HOME") : "c:/Users/Roger";
        std::string cnpmHome=(std::getenv("CNPM_HOME")!=nullptr) ?std::getenv("CNPM_HOME") : ".";
        CLI::App app{"C++ dependency manager"};

        std::string filename = "package.json";
        std::vector<std::string> positional;
        std::string packageName;
        std::string filter;
        std::string workspaces;
        //app.set_help_flag("-h,--help", "Print this help message and exit");
        //app.set_help_all_flag("--help-all", "Expand all help");
        app.get_formatter()->column_width(25);
        app.add_option("-f,--file,custom", positional, "input package");
        app.require_subcommand(0,1);
        bool dev{false};
        bool global{false};
        CLI::App &install = *app.add_subcommand("install", "Install all dependencies for a project")->alias("i");
        CLI::App &init = *app.add_subcommand("init", "Initializes project");
        CLI::App &add = *app.add_subcommand("add", "Installs a package and any packages that it depends on. By default, any new package is installed as a prod dependency");
        add.add_option("name", packageName, "package name");
        add.add_flag("-D,--save-dev", dev, "Save package to your 'devDependencies'");
        CLI::App &link = *app.add_subcommand("link", "Connect the local project to another one")->alias("ln");
        link.add_option("name", packageName, "package name or directory");
        CLI::App &outdated = *app.add_subcommand("outdated", "Check for outdated packages");
        CLI::App &rebuild = *app.add_subcommand("rebuild", "Rebuild a package");
        rebuild.add_option("name", packageName, "package name");
        rebuild.add_flag("--filter", filter, "Filter packages");
        CLI::App &remove = *app.add_subcommand("remove", "Removes packages from cpp_modules and from the project's package.json")->alias("rm");
        remove.add_option("name", packageName, "package name");
        remove.add_flag("-D,--save-dev", dev, "Save package to your 'devDependencies'");
        CLI::App &update = *app.add_subcommand("update", "Updates packages to their latest version based on the specified range")->alias("up");
        CLI::App &prefix = *app.add_subcommand("prefix", "Display prefix");
        prefix.add_flag("-g,--global", global, "Display global prefix'");
        CLI::App &test = *app.add_subcommand("test", R"(Runs a package's "test" script, if one was provided)")->alias("t");
        test.add_flag("--filter", filter, "Filter packages");
        test.add_flag("-w,--ws,--workspaces", filter, "Run each workspace's test script");
        CLI::App &install_test = *app.add_subcommand("install-test", R"(Runs a cnpm install followed immediately by a cnpm test)")->alias("it");
        app.set_config("--config", cnpmHome+"/config.toml", "Read a toml file");
        app.add_option("module-directory")->group("");
        app.add_option("timeout")->group("");
        app.add_option("agent")->group("");
        CLI::App &security = *app.add_subcommand("security", "Security properties in config file");
        security.add_option("ssl-certification-location", sslCertificationLocation, "ssl certification location");
        security.add_option("username", username, "git user name");
        security.add_option("passphrase", passphrase, "git pass phrase");
        security.configurable();
        CLI::App &snap = *app.add_subcommand("snap", "Output snap craft yaml");

        CLI11_PARSE(app, argc, argv);

        std::string moduleDirectory=(app.count("module-directory"))? app.get_option("module-directory")->as<std::string>(): "cpp_modules";
        size_t timeout=(app.count("timeout"))? app.get_option("timeout")->as<size_t>(): 240;
        std::string agent=(app.count("agent"))? app.get_option("agent")->as<std::string>(): "";
        username=(app.got_subcommand("security") && security.count("username"))? security.get_option("username")->as<std::string>(): "anonymous";
        passphrase=(app.got_subcommand("security") && security.count("passphrase"))? security.get_option("passphrase")->as<std::string>(): "";
        for(auto& o : positional | std::views::filter([](std::string& s){return s.ends_with(".json");}))
            filename=o;

        const auto [first, last] = std::ranges::remove_if(positional, [&filename](std::string& s){return s.compare(filename)==0;});
        positional.erase(first, last);

        sylvanmats::npm::graphs::Relational relationalGraph;
        std::vector<std::filesystem::path> packages;
        sylvanmats::io::json::Path monorepoWorkspaces;//="workspaces/*"_jp;
        monorepoWorkspaces["workspaces"]["*"];
        std::vector<std::string_view> workspaceList;
        std::filesystem::path packageRootPath=filename;
        sylvanmats::io::json::Binder jsonRootBinder;
        if(std::filesystem::exists(packageRootPath)){
            std::ifstream is(packageRootPath);
            std::string jsonContent((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
            jsonRootBinder(jsonContent);
            jsonRootBinder(monorepoWorkspaces, [&workspaceList](const sylvanmats::io::json::JsonValue& v){
                if(auto pVal = std::get_if<std::string_view>(&v)) {
                    workspaceList.push_back(*pVal);
                }
            });
        }
        if(workspaceList.size()>0){
            std::cout<<"workspaces: "<<std::endl;
            for(auto& w : workspaceList){
                std::cout<<"\t"<<w<<std::endl;
            }
            for(auto& w : workspaceList){
                std::cout<<"installing workspace "<<w<<std::endl;
                sylvanmats::io::json::Path jp;
                jp["dependencies"];
                bool recursive=false;
                bool wildcard=false;
                if(w.ends_with("/**")){
                    w=w.substr(0, w.length()-3);
                    recursive=true;
                }
                else if(w.ends_with("/*")){
                    w=w.substr(0, w.length()-2);
                    wildcard=true;
                }
                std::filesystem::path searchDirectory = packageRootPath.parent_path() / w;
                // std::cout<<"searchDirectory "<<searchDirectory<<std::endl;
                if (std::filesystem::exists(searchDirectory) && std::filesystem::is_directory(searchDirectory)) {
                    for (const auto& entry : std::filesystem::directory_iterator(searchDirectory)) {
                        // std::cout << "\t\tSearching for workspace package: " << entry.path() << std::endl;
                        if(entry.is_directory()){
                            std::filesystem::path packagePath=entry.path()/"package.json";
                            if(std::filesystem::exists(packagePath)){
                                // std::cout << "\t\tWorkspace package found: " << entry.path() << std::endl;
                                packages.push_back(packagePath);
                                // std::filesystem::path searchDirectory = packagePath.parent_path();
                                // if (recursive && std::filesystem::exists(searchDirectory) && std::filesystem::is_directory(searchDirectory)) {
                                //     for (const auto& entry : std::filesystem::recursive_directory_iterator(searchDirectory)) {
                                //         std::cout << "\t\tSearching for workspace package: " << entry.path() << std::endl;
                                //         if (entry.is_regular_file() && entry.path().filename() == "package.json") {
                                //             std::cout << "\t\tWorkspace package found: " << entry.path().parent_path() << std::endl;
                                //         }
                                //     }
                                // }
                            }
                        }
                    }
                }
            }
        }
        else packages.push_back(filename);

        std::filesystem::path currentDirectory=std::filesystem::current_path();
        currentDirectory=std::filesystem::canonical(currentDirectory);
        for(std::filesystem::path& packagePath : packages){
            std::filesystem::path modulePath=currentDirectory/moduleDirectory;
            if(!std::filesystem::exists(modulePath))std::filesystem::create_directories(modulePath);
            std::string moduleStrPath=modulePath.native_encoded_string();
            sylvanmats::io::json::Binder jsonBinder;
            if(init && !std::filesystem::exists(packagePath)){
                sylvanmats::npm::Initialization initialization;
                initialization(packageName, jsonBinder);
                std::ofstream o(filename.c_str());
                o << std::setw(4) << jsonBinder;
                o.close();
            }
            else if(std::filesystem::exists(packagePath)){
                std::ifstream is(packagePath);
                std::string jsonContent((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
                jsonBinder(jsonContent);
            }
    
            bool updateit=false;
            if(add){
                sylvanmats::npm::Addition addition;
                sylvanmats::io::json::Path jp=Root();
                (dev) ? jp["devDependencies"] : jp["dependencies"];
                if(addition(jsonBinder, jp, packageName)){
                    //filename="test-"+filename;
                    std::ofstream o(filename.c_str());
                    o << std::setw(4) << jsonBinder;
                    updateit=true;
                }
            }
            else if(rebuild){
                sylvanmats::npm::Remodeler remodeler;
                sylvanmats::io::json::Path jp=(dev) ? "devDependencies" :"dependencies";
                if(remodeler(jsonBinder, jp, packageName)){
                    //filename="test-"+filename;
                    std::ofstream o(filename.c_str());
                    o << std::setw(4) << jsonBinder;
                    //updateit=true;
                }
            }
            else if(remove){
                sylvanmats::npm::Removal removal;
                sylvanmats::io::json::Path jp=(dev) ? "devDependencies" :"dependencies";
                if(removal(jsonBinder, jp, packageName)){
                    //filename="test-"+filename;
                    std::ofstream o(filename.c_str());
                    o << std::setw(4) << jsonBinder;
                    updateit=true;
                }
            }
            else if(link){
                std::filesystem::path localPath=packageName;
                std::string moduleName=localPath.filename().native_encoded_string();
                std::filesystem::path localLinkPath="./"+moduleDirectory+"/"+moduleName;
                if(!std::filesystem::exists(localLinkPath) && std::filesystem::exists(localPath)){
                    std::filesystem::path backPath="../";
                    if(localPath.is_relative())
                        std::filesystem::create_directory_symlink(backPath/localPath, localLinkPath);
                    else
                        std::filesystem::create_directory_symlink(localPath, localLinkPath);
                }
                else if(!std::filesystem::exists(localPath))std::cout<<localPath<<" doesn't exist."<<std::endl;
            }
            else if(outdated){
                sylvanmats::npm::Outdated outdated;
                sylvanmats::io::json::Path jp;
                jp["dependencies"];
                outdated(jsonBinder, jp);
                sylvanmats::io::json::Path jp2;
                jp2["devDependencies"];
                outdated(jsonBinder, jp2);
            }
            else if(prefix && global){
                std::filesystem::path appDirectory=std::filesystem::read_symlink(execPath);
                if(appDirectory.has_parent_path())appDirectory=appDirectory.parent_path();
                std::cout<<" "<<appDirectory<<std::endl;
            }
            else if(prefix){
                std::filesystem::path currentDirectory=std::filesystem::current_path();
                currentDirectory=std::filesystem::canonical(currentDirectory);
                bool found=false;
                while(!found && currentDirectory.has_parent_path()){
                
                std::filesystem::path packagePath=currentDirectory/filename;
                std::filesystem::path modulePath=currentDirectory/moduleDirectory;
                if(std::filesystem::exists(packagePath) || std::filesystem::exists(modulePath)){
                    if(std::filesystem::exists(packagePath)){
                        packagePath=std::filesystem::canonical(packagePath);
                        if(packagePath.has_parent_path()){
                            std::cout<<packagePath.parent_path().display_string()<<std::endl;
                            found=true;
                        }
                    }
                    else if(std::filesystem::exists(modulePath)){
                        modulePath=std::filesystem::canonical(modulePath);
                        if(modulePath.has_parent_path()){
                            std::cout<<modulePath.parent_path().display_string()<<std::endl;
                            found=true;
                        }
                    }
                }
                if(!found)currentDirectory=currentDirectory.parent_path();
                }
            }
            else if(snap){
                sylvanmats::npm::Snap snap(moduleDirectory);
                if(snap(jsonBinder, [](std::string& yamlContent){
                    std::string yamlName="snapcraft.yaml";
                    std::ofstream o(yamlName.c_str());
                    o << std::setw(4) << yamlContent;
                    o.close();
                })){
                }
            }

            if(install || install_test || updateit){
                    sylvanmats::io::json::Path jpName;
                    jpName["name"];
                    jsonBinder(jpName, [&relationalGraph](const sylvanmats::io::json::JsonValue& v){
                        if(auto pVal = std::get_if<std::string_view>(&v)) {
                            std::cout<<"\tname? "<<*pVal<<std::endl;
                            relationalGraph(sylvanmats::npm::graphs::project_properties{.name=std::string(*pVal), .description="main project", .url="", .scope="", .module_name="", .branch="", .wildcard="", .already_have_it=true, .is_dev=false});
                        }
                    });
                    sylvanmats::npm::Installation installation(moduleStrPath, timeout, relationalGraph, agent);
                    installation(jsonBinder);
                std::ofstream o("relationalGraph.json");
                o<<relationalGraph;
                o.close();

            }
            if(test || install_test){
                if(!filter.empty()){
                }
                {
                    std::filesystem::path pushDir = std::filesystem::current_path();
                    sylvanmats::io::json::Path jp;
                    jp["scripts"];
                    jsonBinder(jp, [&packagePath, &pushDir](std::string_view key, const sylvanmats::io::json::JsonValue& val){
                        if(key.compare("test")==0){
                            if(auto pVal = std::get_if<std::string_view>(&val)) {
                                std::string command{*pVal};
                                replace(command, "\\\"", "\"");
                                std::cout<<"\ttest : " << command << std::endl;
                                int status=-1;
                                {
                                std::jthread worker([&] {
                                    sylvanmats::npm::async::SubprocessSpawner spawner;
                                    status = spawner("bash", {"-c", command}, packagePath.parent_path());
                                });
                                }
                                // int status=system(command.c_str());
                                std::cout<<"\t"<<key << " : " << status << std::endl;
                            }
                        }
                    });
                    std::filesystem::current_path(pushDir);
                }

            }
            for(auto& o : positional){
                std::cout<<"pos scriptKeys: "<<o<<std::endl;
                sylvanmats::io::json::Path jp;
                jp["scripts"];
                jsonBinder(jp, [&o](std::string_view key, const sylvanmats::io::json::JsonValue& val){
                    if(o.compare(key)==0){
                        std::cout<<"o "<<o<<" "<<key<<std::endl;
                        if(auto pVal = std::get_if<std::string_view>(&val)) {
                            std::string command{*pVal};
                            std::cout<<"\t"<<o << " : " << command << std::endl;
                            replace(command, "\\\"", "\"");
        //                    std::cout<< "command : " << command << std::endl;
                            int status=-1;
                            {
                            std::jthread worker([&] {
                                sylvanmats::npm::async::SubprocessSpawner spawner;
                                status = spawner("bash", {"-c", command});
                            });
                            }
                            // int status=system(command.c_str());
                            std::cout<<"\t"<<o << " : " << status << std::endl;
                        }
                    }
                });
            }
        }
        if(relationalGraph.getNumberOfProjects()>0){
        std::ofstream ofs("meta.mk");
        ofs<<"INCLUDE_DIRS := ";
        relationalGraph([&moduleDirectory, &ofs](size_t idx, std::string_view path){
            std::filesystem::path localPath=moduleDirectory+"/"+path;
            if(std::filesystem::exists(localPath) && std::filesystem::is_directory(localPath)){
                for (auto&& [index, entry] : std::ranges::subrange(std::filesystem::directory_iterator(localPath), std::filesystem::directory_iterator()) | std::views::enumerate) {
                    if(entry.is_directory()){
                        std::filesystem::path includePath=entry.path()/"include";
                        if(std::filesystem::exists(includePath)){
                            std::cout << "\t\t" << includePath.display_string() << std::endl;
                            if(index>0)ofs<<" \\\n\t";
                            if(!path.empty())ofs<<path<<"/";
                            ofs<<entry.path().filename().display_string()<<"/include";
                        }
                    }
                }
            }
        });
        ofs<<"\n\n";
        ofs<<"INCLUDE_FLAGS := $(addprefix -I,$(INCLUDE_DIRS))\n";
        ofs<<"\nCXXFLAGS += -std=c++26 $(INCLUDE_FLAGS)\n";
        ofs.close();
        }
    }
    catch(std::filesystem::filesystem_error &e) {
        std::cout<<"what? "<<e.what() << std::endl;
        return  EXIT_FAILURE;
    }
    catch(const std::exception& e) {
        print_exception(e);
        return  EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
