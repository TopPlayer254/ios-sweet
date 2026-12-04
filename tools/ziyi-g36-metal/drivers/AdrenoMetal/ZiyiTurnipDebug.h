/* SPDX-License-Identifier: MIT */
#pragma once
#include <cstdlib>
#include <string>
class ZiyiTurnipDebug final {
    std::string previous_;
    bool had_;
public:
    ZiyiTurnipDebug():had_(std::getenv("TU_DEBUG")!=nullptr) {
        if(had_)previous_=std::getenv("TU_DEBUG");
        setenv("TU_DEBUG","sysmem,noubwc,nobin,nolrz",1);
    }
    ~ZiyiTurnipDebug() {
        if(had_)setenv("TU_DEBUG",previous_.c_str(),1);
        else unsetenv("TU_DEBUG");
    }
    ZiyiTurnipDebug(const ZiyiTurnipDebug&)=delete;
    ZiyiTurnipDebug&operator=(const ZiyiTurnipDebug&)=delete;
};
