#pragma once
#include <bits/stdc++.h>
namespace exact_pair {
using ll=int64_t;
using namespace std;
using Row=vector<int>;
void check(bool c,const char* msg){if(!c)throw std::logic_error(msg);}
ll score(const Row& c){return accumulate(c.begin(),c.end(),ll(0));}
struct CSR { Row p,e; };
struct DSU{
    vector<int> a;
    explicit DSU(int n):a(n,-1){}
    int root(int u){while(a[u]>=0){if(a[a[u]]>=0)a[u]=a[a[u]];u=a[u];}return u;}
    void join(int x,int y){x=root(x);y=root(y);if(x==y)return;if(a[x]>a[y])swap(x,y);a[x]+=a[y];a[y]=x;}
};
// Iterative Tarjan. IDs are in reverse topological order.
vector<int> condense(const CSR& g,int n,int& count,int& largest){
    vector<int> number(n,-1),low(n),part(n,-1),pending;
    struct Frame{int u,k;};vector<Frame> frames;
    int t=0;count=largest=0;
    auto enter=[&](int x){
        low[x]=number[x]=t++;pending.push_back(x);frames.push_back({x,g.p[x]});
    };
    for(int i=0;i<n;i++)if(number[i]<0){
        enter(i);
        while(!frames.empty()){
            int u=frames.back().u;
            if(frames.back().k<g.p[u+1]){
                int v=g.e[frames.back().k++];
                if(number[v]<0)enter(v);
                else if(part[v]<0)low[u]=min(low[u],number[v]);
            }else{
                if(low[u]==number[u]){
                    int v,sz=0;
                    do{v=pending.back();pending.pop_back();part[v]=count;++sz;}while(v!=u);
                    ++count;largest=max(largest,sz);
                }
                frames.pop_back();
                if(!frames.empty()){
                    int par=frames.back().u;low[par]=min(low[par],low[u]);
                }
            }
        }
    }
    return part;
}
struct Flow{
    struct Edge{int v,next;ll c;};
    vector<Edge> e;
    vector<int> head,lev,ptr,q,path;
    int s,t;
    explicit Flow(int k):head(k+2,-1),lev(k+2),q(k+2),s(k),t(k+1){}
    void add(int u,int v,ll cap){
        check(e.size() < size_t(INT_MAX-1),"flow index overflow");
        int k=int(e.size());
        e.push_back({v,head[u],cap});head[u]=k;
        e.push_back({u,head[v],0});head[v]=k+1;
    }
    bool layer(){
        fill(lev.begin(),lev.end(),-1);lev[s]=0;
        int end=1;q[0]=s;
        for(int k=0;k<end;k++){
            int u=q[k];
            for(int i=head[u];i!=-1;i=e[i].next){
                int v=e[i].v;
                if(e[i].c>0&&lev[v]<0){q[end++]=v;lev[v]=lev[u]+1;}
            }
        }
        return lev[t]!=-1;
    }
    ll run(){
        ll flow=0;
        while(layer()){
            ptr=head;path.clear();int u=s;
            while(true){
                if(u==t){
                    ll f=numeric_limits<ll>::max();
                    for(int i:path)f=min(f,e[i].c);
                    flow+=f;
                    for(int i:path){e[i].c-=f;e[i^1].c+=f;}
                    u=s;path.clear();continue;
                }
                int& i=ptr[u];
                while(i!=-1 && (!e[i].c||lev[e[i].v]!=lev[u]+1))i=e[i].next;
                if(i!=-1){path.push_back(i);u=e[i].v;continue;}
                lev[u]=-1;
                if(u==s)break;
                u=e[path.back()^1].v;path.pop_back();
            }
        }
        return flow;
    }
    void certify(ll value)const{
        vector<ll> net(head.size(),0);ll cut=0;
        for(size_t i=0;i<e.size();i+=2){
            int u=e[i+1].v,v=e[i].v;
            check(e[i].c>=0&&e[i+1].c>=0,"residual");
            net[u]+=e[i+1].c;net[v]-=e[i+1].c;
            if(lev[u]>=0&&lev[v]<0)cut+=e[i].c+e[i+1].c;
        }
        check(lev[s]>=0&&lev[t]<0&&cut==value&&net[s]==value&&net[t]==-value,"min cut");
        for(int i=0;i<s;i++)check(net[i]==0,"flow conservation");
    }
};


// Choosing y[u] implies choosing y[v] wherever y[u]==x[v] on an edge.
// Solve the resulting maximum closure by min-cut after condensation.
Row fuse(const Row& x,const Row& y,const vector<Row>& adjacency_list){
    struct { int d,nscc,mscc; ll positive=0,flow,exact; Row z; } r;
    ll initial=score(x);
    vector<int> vertex;
    for(int u=0;u<int(x.size());u++)if(x[u]!=y[u])vertex.push_back(u);
    int n=r.d=(int)vertex.size();
    if(!n)return x;
    CSR g;
    {
        vector<int> id(x.size(),-1);
        for(int i=0;i<n;i++)id[vertex[i]]=i;
        g.p.resize(n+1);
        g.e.reserve(2ULL*n);
        for(int i=0;i<n;i++){
            int u=vertex[i];
            for(int v:adjacency_list[u]){
                if(y[u]==x[v]){
                    check(id[v]>=0,"invalid parent");
                    check(g.e.size() < size_t(INT_MAX),"dependency index overflow");
                    g.e.push_back(id[v]);
                }
            }
            g.p[i+1]=int(g.e.size());
        }
    }
    auto weight=[&](int i)->ll{return ll(x[vertex[i]])-y[vertex[i]];};
    auto c=condense(g,n,r.nscc,r.mscc);
    vector<ll> sum(r.nscc);
    for(int i=0;i<n;i++)sum[c[i]]+=weight(i);
    Flow f(r.nscc);
    for(int i=0;i<r.nscc;i++){
        if(sum[i]>0){r.positive+=sum[i];f.add(f.s,i,sum[i]);}
        if(sum[i]<0)f.add(i,f.t,-sum[i]);
    }
    for(int u=0;u<n;u++)for(int k=g.p[u];k<g.p[u+1];k++){
        int a=c[u],b=c[g.e[k]];
        if(a!=b){check(a>b,"condensation order");f.add(a,b,r.positive+1);}
    }
    r.flow=f.run();
    r.z=x;
    for(int i=0;i<n;i++)if(f.lev[c[i]]>=0)r.z[vertex[i]]=y[vertex[i]];
    r.exact=initial-r.positive+r.flow;
    f.certify(r.flow);
    check(score(r.z)==r.exact && r.exact<=min(initial,score(y)),"objective or dominance");
    return std::move(r.z);
}

// If choosing y[u] and keeping x[v] would clash, put u and v in
// the same patch. Independent patches may choose different parents.
Row patches(const Row& x, const Row& y, const vector<Row>& graph) {
    const int n = int(x.size());
    DSU components(n);
    for (int u = 0; u < n; ++u) {
        if (x[u] == y[u]) continue;
        for (int v : graph[u])
            if (y[u] == x[v]) components.join(u, v);
    }
    vector<ll> gain(n);
    for (int u = 0; u < n; ++u)
        gain[components.root(u)] += ll(x[u]) - y[u];
    Row result = x;
    for (int u = 0; u < n; ++u)
        if (gain[components.root(u)] > 0) result[u] = y[u];
    return result;
}
} // namespace exact_pair
