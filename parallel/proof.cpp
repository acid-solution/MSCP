// Exhaustive small-graph check of the zero-based two-parent kernel.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>
using namespace std;
using Row=vector<int>;
vector<Row> adjacency_list;
#include "fusion.h"
#include "SerialRandom.h"
int main(){
    SerialRandom rng;
    rng.seed(1);
    if(rng()!=1804289383u || rng()!=846930886u)return 5;
#ifdef __GLIBC__
    for(int seed=1;seed<=10;seed++){
        rng.seed(seed);
        srand(seed);
        for(int i=0;i<10000;i++)if(rng()!=unsigned(rand()))return 6;
    }
#endif
    mt19937 random(20261212);
    int count=0,improve=0;
    for(int n=1;n<=12;n++)for(int it=0;it<128;it++){
        adjacency_list.assign(n,Row());
        for(int i=0;i<n;i++)for(int j=0;j<i;j++)if(int(random()%100)<it%101){
            adjacency_list[i].push_back(j);adjacency_list[j].push_back(i);
        }
        auto color=[&](){
            Row v(n,-1),order(n);iota(order.begin(),order.end(),0);
            shuffle(order.begin(),order.end(),random);
            for(int i:order){
                int c=random()%3;
                for(;;c++){
                    bool ok=true;
                    for(int j:adjacency_list[i])if(v[j]==c)ok=false;
                    if(ok)break;
                }
                v[i]=c;
            }
            return v;
        };
        auto valid=[&](const Row& v){
            for(int i=0;i<n;i++)for(int j:adjacency_list[i])if(v[i]==v[j])return false;
            return true;
        };
        Row x=color(),y=it?color():x,z=exact_pair::fuse(x,y,adjacency_list);
        Row parts=exact_pair::patches(x,y,adjacency_list);
        if(!valid(z))return 1;
        for(int i=0;i<n;i++)if(z[i]!=x[i]&&z[i]!=y[i])return 2;
        auto best=min(exact_pair::score(x),exact_pair::score(y));
        if(!valid(parts)||exact_pair::score(parts)>best||exact_pair::score(z)>exact_pair::score(parts))return 4;
        if(exact_pair::score(z)<best)improve++;
        Row cand(n);
        for(int mask=0;mask<(1<<n);mask++){
            for(int i=0;i<n;i++)cand[i]=(mask>>i)&1?x[i]:y[i];
            if(valid(cand))best=min(best,exact_pair::score(cand));
        }
        if(best!=exact_pair::score(z))return 3;
        count++;
    }
    cout<<"pairs="<<count<<" strict="<<improve<<" all optimal and legal\n";
}
