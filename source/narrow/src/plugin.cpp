#include "plugin.hpp"
extern Model* modelBlindPanel;
extern Model* modelOntologicalMetronomes;
Plugin* pluginInstance;
void init(Plugin* p) {
    pluginInstance=p;
    modelBlindPanel->hidden=true;
    modelOntologicalMetronomes->hidden=true;
    p->addModel(modelBlindPanel);
    p->addModel(modelNarrow);
    p->addModel(modelOntologicalMetronomes);
}
