#include "aim_reference_v1.hpp"
#include <iostream>
#include <iomanip>
#include <limits>
int main() {
    using namespace aim_reference_v1;
    std::array<double,8> probe{};
    probe[0]=std::numeric_limits<double>::quiet_NaN();
    if (from_features(probe,.2)) return 2;
    probe={};probe[6]=std::numeric_limits<double>::infinity();
    if (from_features(probe,.2)) return 3;
    std::cout << std::setprecision(17);
    char mode;
    while (std::cin >> mode) {
        ViewBasis b;double age=0,yaw=0,pitch=0;
        for(double& v:b.features) if(!(std::cin>>v))return 4;
        if(!(std::cin>>b.future_seconds>>age))return 4;
        std::optional<Score> q;
        if(mode=='F')q=from_features(b.features,b.future_seconds,age);
        else if(mode=='V') {
            if(!(std::cin>>b.reference_yaw>>b.reference_pitch>>b.reference_yaw_rate>>
                 b.reference_pitch_rate>>b.distance>>b.panel_width>>b.panel_height>>yaw>>pitch))return 4;
            q=evaluate(b,yaw,pitch,age);
        } else return 5;
        if(q)std::cout<<q->score01<<' '<<q->e<<' '<<q->m<<' '<<q->phi<<'\n';
        else std::cout<<"null\n";
    }
}
