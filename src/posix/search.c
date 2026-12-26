/* AVL tree. A node address also addresses the caller's key pointer.
   Link rotations preserve every surviving node and its key. */
#include <search.h>
#include <stdlib.h>

typedef struct Node {
    const void *key;
    struct Node *link[2];
    int height;
} Node;

typedef int (*Compare)(const void *,const void *);

static int height(const Node *n){return n?n->height:0;}

static void update(Node *n)
{
    int l=height(n->link[0]),r=height(n->link[1]);
    n->height=1+(l>r?l:r);
}

static Node *rotate(Node *n,int dir)
{
    Node *top=n->link[dir];
    n->link[dir]=top->link[!dir];
    top->link[!dir]=n;
    update(n);
    update(top);
    return top;
}

static Node *balance(Node *n)
{
    int delta=height(n->link[1])-height(n->link[0]);
    if(delta>=-1 && delta<=1){update(n);return n;}
    int dir=delta>0;
    Node *side=n->link[dir];
    if(height(side->link[!dir])>height(side->link[dir]))
        n->link[dir]=rotate(side,!dir);
    return rotate(n,dir);
}

void *tfind(const void *key,void *const *root,Compare cmp)
{
    Node *n=root?*root:NULL;
    while(n){
        int order=cmp(key,n->key);
        if(!order) return n;
        n=n->link[order>0];
    }
    return NULL;
}

static Node *insert(Node *n,const void *key,Compare cmp,Node **match)
{
    if(!n){
        n=malloc(sizeof *n);
        if(n) *n=(Node){.key=key,.height=1};
        *match=n;
        return n;
    }
    int order=cmp(key,n->key);
    if(!order){*match=n;return n;}
    int dir=order>0;
    n->link[dir]=insert(n->link[dir],key,cmp,match);
    return balance(n);
}

void *tsearch(const void *key,void **root,Compare cmp)
{
    if(!root) return NULL;
    Node *match;
    *root=insert(*root,key,cmp,&match);
    return match;
}

static Node *detach_min(Node *n,Node **first)
{
    if(!n->link[0]){*first=n;return n->link[1];}
    n->link[0]=detach_min(n->link[0],first);
    return balance(n);
}

static Node *erase(Node *parent,Node *n,const void *key,Compare cmp,void **result)
{
    if(!n) return NULL;
    int order=cmp(key,n->key);
    if(order){
        int dir=order>0;
        n->link[dir]=erase(n,n->link[dir],key,cmp,result);
        return balance(n);
    }
    /* The return value for deleting the root is unspecified. Never
       return a dangling pointer, even when deleting the last key. */
    static const Node empty;
    Node *next=n->link[0];
    if(!next) next=n->link[1];
    else if(n->link[1]){
        Node *right=detach_min(n->link[1],&next);
        next->link[0]=n->link[0];
        next->link[1]=right;
        next=balance(next);
    }
    free(n);
    *result=parent?parent:next?next:(void *)&empty;
    return next;
}

void *tdelete(const void *key,void **root,Compare cmp)
{
    if(!root) return NULL;
    void *result=NULL;
    *root=erase(NULL,*root,key,cmp,&result);
    return result;
}

typedef void (*Action)(const void *,VISIT,int);

static void visit(const Node *n,Action fn,int depth)
{
    if(!n->link[0] && !n->link[1]){fn(n,leaf,depth);return;}
    fn(n,preorder,depth);
    if(n->link[0]) visit(n->link[0],fn,depth+1);
    fn(n,postorder,depth);
    if(n->link[1]) visit(n->link[1],fn,depth+1);
    fn(n,endorder,depth);
}

void twalk(const void *root,Action fn){if(root && fn) visit(root,fn,0);}

void tdestroy(void *root,void (*release)(void *))
{
    Node *n=root;
    if(!n) return;
    tdestroy(n->link[0],release);
    tdestroy(n->link[1],release);
    if(release) release((void *)n->key);
    free(n);
}
