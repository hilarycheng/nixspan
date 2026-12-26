#pragma once
/* Only installed interpreters. No PATH search, command string or supplied options. */
static int ns_shebang(const char *data,size_t size)
{
    if(size<3 || data[0]!='#' || data[1]!='!') return 0;
    size_t n=2;
    while(n<size && data[n]!='\n'){
        if(!data[n]) return 0;
        n++;
    }
    if(n==256) return 0;
    if(n>2 && data[n-1]=='\r') --n;
    while(n>2 && (data[n-1]==' ' || data[n-1]=='\t')) --n;
    size_t i=2;
    while(i<n && (data[i]==' ' || data[i]=='\t')) ++i;
    if(n-i>12 && !memcmp(data+i,"/usr/bin/env",12) &&
       (data[i+12]==' ' || data[i+12]=='\t')){
        i+=12;
        while(i<n && (data[i]==' ' || data[i]=='\t')) ++i;
    }else if(n-i>=5 && !memcmp(data+i,"/bin/",5)) i+=5;
    else if(n-i>=9 && !memcmp(data+i,"/usr/bin/",9)) i+=9;
    else return 0;
    if(n-i==2 && !memcmp(data+i,"sh",2)) return 1;
    if(n-i==4 && !memcmp(data+i,"bash",4)) return 2;
    if(n-i==6 && !memcmp(data+i,"python",6)) return 3;
    if(n-i==7 && !memcmp(data+i,"python3",7)) return 4;
    return 0;
}
