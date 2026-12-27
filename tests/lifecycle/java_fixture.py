"""Stage the unmodified Microsoft OpenJDK, Apache Maven and Maven Wrapper ZIPs offline."""
from hashlib import file_digest
from zipfile import ZipFile

JDK = 'microsoft-jdk-25.0.5.1-1-windows-x64.zip'
MAVEN = 'apache-maven-3.9.16-bin.zip'
WRAPPER = 'maven-wrapper-distribution-3.3.4-only-script.zip'
SOURCE = 'maven-wrapper-3.3.4-source-release.zip'
DIGESTS = {
    JDK: '0c5f4cbd780990d48727d7b65a7be042936548938b286587748f1c71415cf8ee',
    MAVEN: '5af3b743dd8b876b5c45da33b676251e5f1687712644abb4ee519ca56e1d89ce',
    WRAPPER: '6cb584c2bc907b849a0b931d8266d3ff3214cdd3127115ed4f49fb7176413d36',
    SOURCE: '34dc90bd52f91e35728efbbcd23b2f28851bfb5960e755ecdb48917e82aee6f7',
}


def stage(cache, work):
    for name, digest in DIGESTS.items():
        with (cache / name).open('rb') as source:
            if file_digest(source, 'sha256').hexdigest() != digest:
                raise ValueError(name)
    with ZipFile(cache / WRAPPER) as wrapper, ZipFile(cache / SOURCE) as sources:
        script = wrapper.read('mvnw')
        template = sources.read('maven-wrapper-3.3.4/maven-wrapper-distribution/src/resources/only-mvnw')
        if script != template.replace(b'@@project.version@@', b'3.3.4'):
            raise ValueError('Unexpected wrapper script')
        (work / 'mvnw').write_bytes(script)

    # Match the wrapper's directory calculation. Even a cache miss must
    # never resolve a remote URL on the offline Windows builder.
    url = 'file:///' + MAVEN
    key = 0
    for char in url.encode('ascii'):
        key = (key * 31 + char) & 0xffffffff
    properties = work / '.mvn/wrapper/maven-wrapper.properties'
    properties.parent.mkdir(parents=True)
    properties.write_bytes(f'distributionUrl={url}\ndistributionSha256Sum={DIGESTS[MAVEN]}\n'.encode())
    with ZipFile(cache / MAVEN) as archive:
        archive.extractall(work / 'maven')
    dist = work / 'm2/wrapper/dists/apache-maven-3.9.16'
    dist.mkdir(parents=True)
    (work / 'maven/apache-maven-3.9.16').rename(dist / f'{key:x}')
    with ZipFile(cache / JDK) as archive:
        archive.extractall(work / 'Java SDK')
    return work / 'Java SDK/jdk-25.0.5.1+2'
