#include <cassert>
#include <cmath>
#include <iostream>
#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>

int main(int argc,char** argv) {
    assert(argc==3);
    for(int i=1;i<argc;++i){
        NSVGimage* img=nsvgParseFromFile(argv[i],"px",75.f);
        assert(img);
        assert(std::abs(img->width-300.f)<.2f);
        assert(std::abs(img->height-379.43f)<.2f);
        unsigned count=0;
        for(NSVGshape* s=img->shapes;s;s=s->next)++count;
        assert(count>80);
        std::cout<<argv[i]<<": "<<img->width<<" x "<<img->height<<" px, "<<count<<" shapes parsed\n";
        nsvgDelete(img);
    }
}

